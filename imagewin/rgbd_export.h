// SPDX-License-Identifier: GPL-2.0-or-later
// Optional Linux RGB-D output. See docs/rgbd.md for the byte format.
#pragma once

#ifdef __linux__
#include <SDL3/SDL.h>
#include <algorithm>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <fcntl.h>
#include <mutex>
#include <sys/mman.h>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>

class Rgbd_export {
	struct Transfer {
		SDL_GPUTransferBuffer* buffer = nullptr;
		SDL_GPUFence*          fence  = nullptr;
		bool                   depth  = false;
		Uint32                 origin = 0;
	} queue[3];

	SDL_GPUDevice* device = nullptr;
	SDL_Texture* targets[2]{};
	Uint32* header = nullptr;
	Uint32 width = 0, height = 0, bytes = 0;
	size_t length = 0;
	std::thread worker;
	std::mutex mutex;
	std::condition_variable pending;
	int head = 0, count = 0;
	bool stopping = false;

	// Claim an empty slot. The consumer may be stalled or disconnected.
	// Dropping a frame is preferable to delaying the game.
	void publish(const Transfer& job) {
		for (unsigned i = 0; i < 3; ++i) {
			Uint32 free = 0;
			if (!__atomic_compare_exchange_n(header + 4 + i, &free, 1, false, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED)) {
				continue;
			}
			const void* data = SDL_MapGPUTransferBuffer(device, job.buffer, false);
			if (data) {
				auto* dst = reinterpret_cast<Uint8*>(header) + 64 + i * bytes;
				std::memcpy(dst, data, bytes);
				SDL_UnmapGPUTransferBuffer(device, job.buffer);
				// The three formerly reserved words belong to their slots.
				header[i == 0 ? 7 : 13 + i] = job.origin;
				const Uint64 timestamp = SDL_GetTicksNS();
				std::memcpy(header + 8 + 2 * i, &timestamp, sizeof(timestamp));
				__atomic_store_n(header + 4 + i, job.depth ? 2u : 3u, __ATOMIC_RELEASE);
			} else {
				__atomic_store_n(header + 4 + i, 0u, __ATOMIC_RELEASE);
			}
			return;
		}
	}

	void run() {
		std::unique_lock<std::mutex> lock(mutex);
		for (;;) {
			pending.wait(lock, [this] { return count || stopping; });
			if (!count) {
				return;
			}
			Transfer& job = queue[head];
			lock.unlock();
			if (SDL_WaitForGPUFences(device, true, &job.fence, 1)) {
				publish(job);
			}
			SDL_ReleaseGPUFence(device, job.fence);
			lock.lock();
			head = (head + 1) % 3;
			--count;
		}
	}

public:
	bool open(SDL_Renderer* renderer, const char* path) {
		device = SDL_GetGPURendererDevice(renderer);
		if (!device || SDL_BYTEORDER != SDL_LIL_ENDIAN) {
			return false;
		}
		const int fd = ::open(path, O_RDWR | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
		if (fd < 0) {
			return false;
		}
		struct stat st{};
		Uint32 desc[4]{};
		const bool valid = !fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_uid == geteuid() && !(st.st_mode & 077)
				&& pread(fd, desc, sizeof(desc), 0) == sizeof(desc) && !std::memcmp(desc, "RGBD0001", 8);
		width = desc[2];
		height = desc[3];
		if (!valid || !width || width > 4096 || !height || height > 4096 || width % 64) {
			close(fd);
			return false;
		}
		bytes = width * height * 8;
		length = 64 + 3 * bytes;
		void* ptr = st.st_size == static_cast<off_t>(length)
				? mmap(nullptr, length, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0) : MAP_FAILED;
		close(fd);
		if (ptr == MAP_FAILED) {
			return false;
		}
		header = static_cast<Uint32*>(ptr);
		for (auto& target : targets) {
			target = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET, int(width), int(height));
			if (!target || !texture(target)) {
				return false;
			}
		}
		if (!SDL_SetTextureBlendMode(targets[0], SDL_BLENDMODE_NONE)
			|| !SDL_SetTextureBlendMode(targets[1], SDL_BLENDMODE_BLEND_PREMULTIPLIED)) {
			return false;
		}
		SDL_GPUTransferBufferCreateInfo info{};
		info.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD;
		info.size = bytes;
		for (auto& job : queue) {
			job.buffer = SDL_CreateGPUTransferBuffer(device, &info);
			if (!job.buffer) {
				return false;
			}
		}
		worker = std::thread(&Rgbd_export::run, this);
		SDL_Log("RGB-D output %ux%u", width, height);
		return true;
	}

	~Rgbd_export() {
		if (worker.joinable()) {
			{
				std::lock_guard<std::mutex> lock(mutex);
				stopping = true;
			}
			pending.notify_one();
			worker.join();
		}
		for (auto& job : queue) {
			if (job.buffer) {
				SDL_ReleaseGPUTransferBuffer(device, job.buffer);
			}
		}
		for (auto* target : targets) {
			if (target) {
				SDL_DestroyTexture(target);
			}
		}
		if (header) {
			munmap(header, length);
		}
	}

	static SDL_GPUTexture* texture(SDL_Texture* target) {
		return static_cast<SDL_GPUTexture*>(SDL_GetPointerProperty(
				SDL_GetTextureProperties(target), SDL_PROP_TEXTURE_GPU_TEXTURE_POINTER, nullptr));
	}

	SDL_Texture* world() const { return targets[0]; }

	void begin_overlay(SDL_Renderer* renderer) {
		SDL_SetRenderTarget(renderer, targets[1]);
		Uint8 r, g, b, a;
		SDL_GetRenderDrawColor(renderer, &r, &g, &b, &a);
		SDL_SetRenderDrawColor(renderer, 0, 0, 0, 0);
		SDL_RenderClear(renderer);
		SDL_SetRenderDrawColor(renderer, r, g, b, a);
	}

	void mirror(SDL_Renderer* renderer, SDL_Texture* screen) {
		SDL_SetRenderTarget(renderer, screen);
		for (auto* target : targets) {
			SDL_RenderTexture(renderer, target, nullptr, nullptr);
		}
	}

	// SDL submits the render work at present. Queue both planes together
	// afterwards so a late consumer can never mix consecutive frames.
	void submit(bool depth, int x, int y, float fx, float fy) {
		std::unique_lock<std::mutex> lock(mutex);
		if (count == 3) {
			return;
		}
		Transfer& job = queue[(head + count) % 3];
		lock.unlock();
		auto* cmd = SDL_AcquireGPUCommandBuffer(device);
		if (!cmd) {
			return;
		}
		auto* pass = SDL_BeginGPUCopyPass(cmd);
		if (!pass) {
			SDL_CancelGPUCommandBuffer(cmd);
			return;
		}
		SDL_GPUTextureRegion src{};
		src.w = width;
		src.h = height;
		src.d = 1;
		SDL_GPUTextureTransferInfo dst{};
		dst.transfer_buffer = job.buffer;
		dst.pixels_per_row = width;
		dst.rows_per_layer = height;
		for (auto* target : targets) {
			src.texture = texture(target);
			SDL_DownloadFromGPUTexture(pass, &src, &dst);
			dst.offset += bytes / 2;
		}
		SDL_EndGPUCopyPass(pass);
		job.fence = SDL_SubmitGPUCommandBufferAndAcquireFence(cmd);
		if (job.fence) {
			job.depth = depth;
			// A wrapped source origin and a signed fractional correction per
			// axis. Snapshot now, before the next game frame moves the view.
			auto axis = [](int pos, float fraction) {
				const auto sub = std::clamp(std::lround(128.f * fraction), -127L, 127L);
				return (Uint32(pos) & 255u) | ((Uint32(sub) & 255u) << 8);
			};
			job.origin = depth ? axis(x, fx) | (axis(y, fy) << 16) : 0;
			lock.lock();
			++count;
			pending.notify_one();
		}
	}
};
#endif

// Mix only across exposed meadow, track and soil. Use neighbours' actual
// palette colours in sRGB, retaining each pixel's local grain and ruts.
vec3 verge_colour(ivec2 t, int m, vec3 colour, vec2 world) {
    const ivec2 ring[8]=ivec2[8](ivec2(1,0),ivec2(-1,0),ivec2(0,1),ivec2(0,-1),
                               ivec2(1,1),ivec2(-1,-1),ivec2(1,-1),ivec2(-1,1));
    float luma=dot(colour,vec3(.30,.59,.11));
    float pale=m==MAT_SAND ? smoothstep(.28,.45,luma) : 0.;
    vec3 other=vec3(0.);
    float share=0., total=0.;
    ivec2 limit=ivec2(tex_size.xy)-1;
    // Desktop shades at output resolution. Use the inner cross and the
    // outer diagonals there. The native-size headset pass samples both rings.
#ifdef RELIT_NATIVE_PASS
    const int taps=16;
#else
    int taps=pass.w>.5 ? 16 : 8;
#endif
    for(int sample_id=0;sample_id<taps;sample_id++) {
        int k=taps==8 && sample_id>=4 ? sample_id+8 : sample_id;
        int r=k<8 ? (k<4?3:2) : (k<12?7:5);
        ivec2 q=clamp(t+ring[k&7]*r,ivec2(0),limit);
        vec4 g=texelFetch(u_gbuf,q,0);
        int n=material_of(g);
        if(flags_of(g)!=GROUND || (n!=MAT_GRASS && !sandy(n))) continue;
        float weight=k<8 ? 1. : .7;
        total+=weight;
        if(n==MAT_GRASS && m==MAT_GRASS) continue;
        int idx=int(texelFetch(u_index,q,0).r*255.+.5);
        vec3 c=texelFetch(u_palette,ivec2(idx,0),0).rgb;
        if(m!=MAT_GRASS && n!=MAT_GRASS) {
            float sand=n==MAT_SAND ? smoothstep(.28,.45,dot(c,vec3(.30,.59,.11))) : 0.;
            weight*=smoothstep(.42,.93,abs(sand-pale))*.65;
        }
        share+=weight;
        other+=weight*c;
    }
    if(share<.01) return colour;
    float patchiness=noise(world*.17+6.8);
    float amount=smoothstep(.015,.66,share/total)*(.48+.19*patchiness);
    vec3 incoming=other/share;
    // Keep dark wheel grooves and pale grains legible at a blended edge.
    float local=clamp(luma/max(.06,dot(incoming,vec3(.30,.59,.11))),.62,1.42);
    incoming*=mix(1.,local,m==MAT_TRACK?.64:.23);
    return mix(colour,incoming,amount);
}

// Height and analytic derivatives of one smooth layer of wind-packed snow.
vec3 powder_layer(vec2 world,vec2 frequency) {
    vec2 p=world*frequency;
    vec2 cell=floor(p),f=fract(p);
    vec2 u=f*f*(3.-2.*f),du=6.*f*(1.-f)*frequency;
    float a=hash12(cell),b=hash12(cell+vec2(1.,0.));
    float c=hash12(cell+vec2(0.,1.)),d=hash12(cell+1.);
    float lo=mix(a,b,u.x),hi=mix(c,d,u.x);
    return vec3(mix(lo,hi,u.y)-.5,mix(b-a,d-c,u.y)*du.x,(hi-lo)*du.y);
}

vec3 powder_surface(vec2 world) {
    return 5.4*powder_layer(world,vec2(.03125,.046875))+
           1.65*powder_layer(world+17.,vec2(.078125,.125));
}

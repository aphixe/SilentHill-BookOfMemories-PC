#version 450
// Final game image, before the native settings overlay.
layout(set=2,binding=0) uniform sampler2D frame;
layout(std140,set=3,binding=0) uniform Display {
    vec4 rect;    // inverse dimensions, origin
    vec4 mode;    // CRT, cartoon, rolling band, phase
    vec4 tube;    // bloom, vignette, curvature, scanlines
    vec4 roll;    // intensity, width, bloom radius, scanline count
    vec4 ink;     // levels, stroke width, opacity, edge threshold
    vec4 light;   // intensity, width, direction, saturation
} u;
layout(location=0) out vec4 color;

vec3 tap(vec2 p) { return textureLod(frame,p,0.0).rgb; }
float luma(vec3 c) { return dot(c,vec3(.299,.587,.114)); }
vec3 bright(vec2 p) {
    vec3 c=tap(p);
    return c*smoothstep(.28,.9,max(max(c.r,c.g),c.b));
}
vec3 glow(vec2 p,vec2 d) {
    vec2 e=vec2(d.x,-d.y)*.707;
    vec2 f=d*.707;
    return (bright(p+d.xy*vec2(1,0))+bright(p-d.xy*vec2(1,0))+
            bright(p+d.xy*vec2(0,1))+bright(p-d.xy*vec2(0,1))+
            bright(p+e)+bright(p-e)+bright(p+f)+bright(p-f))*.125;
}
vec3 cartoon(vec2 p,vec2 pixel,vec3 c) {
    vec2 x=vec2(pixel.x,0)*u.ink.y, y=vec2(0,pixel.y)*u.ink.y;
    vec3 a=tap(p-x), b=tap(p+x), d=tap(p-y), e=tap(p+y);
    float edge=max(length(a-b),length(d-e))*.58;
    float stroke=smoothstep(u.ink.w,u.ink.w+.16,edge);
    vec3 base=mix((a+b+d+e+4.*c)*.125,c,stroke);
    float v=luma(base);
    float bands=u.ink.x;
    float t=v*bands;
    float shade=(floor(t)+smoothstep(.40,.60,fract(t)))/bands;
    vec3 paint=mix(vec3(v),base,u.light.w)*((mix(v,shade,.75)+.025)/(v+.025));
    // Light the bright side of a contrast boundary from a chosen direction.
    vec2 dir=vec2(cos(u.light.z),sin(u.light.z))*pixel*u.light.y;
    float rim=smoothstep(.035,.42,v-luma(tap(p+dir)));
    paint+=vec3(1.,.91,.74)*u.light.x*rim*(1.-clamp(paint,0.,1.));
    return paint*(1.-stroke*u.ink.z);
}
void main() {
    vec2 uv=(gl_FragCoord.xy-u.rect.zw)*u.rect.xy;
    vec2 q=uv*2.-1.;
    bool crt=u.mode.x>0.;
    if(crt) uv=.5+.5*q*(1.+u.tube.z*q.yx*q.yx);
    vec2 pixel=u.rect.xy*max(1.,1./(720.*u.rect.y));
    vec3 c=tap(uv);
    if(u.mode.y>0.) c=cartoon(uv,pixel,c);
    if(crt) {
        if(u.tube.x>0.) {
            vec2 stepUV=pixel*u.roll.z;
            vec3 halo=mix(glow(uv,stepUV*.42),glow(uv,stepUV),.40);
            c+=u.tube.x*halo*(1.-clamp(c,0.,1.));
        }
        float lines=min(u.roll.w,.46/u.rect.y);
        float scan=.5+.5*cos(6.2831853*uv.y*lines);
        c*=1.+u.tube.w*(.22-scan);
        if(u.mode.z>0.) {
            float delta=(uv.y-mix(-u.roll.y,1.+u.roll.y,u.mode.w))/u.roll.y;
            c+=u.roll.x*exp(-4.*delta*delta)*(.09+.55*c);
        }
        c*=1.-u.tube.y*smoothstep(.18,1.98,dot(q,q));
        vec2 border=min(uv,1.-uv)/u.rect.xy;
        c*=smoothstep(-.35,.65,min(border.x,border.y));
    }
    color=vec4(clamp(c,0.,1.),1.);
}

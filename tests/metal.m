#import <Foundation/Foundation.h>
#import <IOKit/IOKitLib.h>
#import <IOSurface/IOSurface.h>
#import <Metal/Metal.h>

extern void gpu_memory(const char *when) __attribute__((weak_import));

static void step(const char *name) { printf("STEP %s\n", name), fflush(stdout); }

static NSString *const SOURCE = @"#include <metal_stdlib>\n"
"using namespace metal;\n"
"struct V { float4 at [[position]]; float2 uv; float4 color; };\n"
"struct In { float2 at [[attribute(0)]]; float4 color [[attribute(1)]]; };\n"
"vertex V tri(uint i [[vertex_id]], constant float4 &tint [[buffer(0)]]) {\n"
"  float2 p[3] = {float2(-1, -1), float2(3, -1), float2(-1, 3)};\n"
"  return {float4(p[i], 0.5, 1), p[i] * 0.5 + 0.5, tint}; }\n"
"vertex V fed(In in [[stage_in]]) { return {float4(in.at, 0.25, 1), in.at, in.color}; }\n"
"fragment float4 solid(V in [[stage_in]]) { return in.color; }\n"
"fragment half4 textured(V in [[stage_in]], texture2d<half> t [[texture(0)]], sampler s [[sampler(0)]]) { return t.sample(s, in.uv) * half4(in.color); }\n"
"kernel void twice(device uint *p [[buffer(0)]], constant uint &k [[buffer(1)]], uint i [[thread_position_in_grid]]) { p[i] = p[i] * k + i; }\n"
"kernel void paint(texture2d<float, access::write> t [[texture(0)]], uint2 at [[thread_position_in_grid]]) { t.write(float4(at.x / 64.0, at.y / 64.0, 0, 1), at); }\n";

static void finish(id<MTLCommandBuffer> b, const char *name)
{
    [b commit];
    [b waitUntilCompleted];
    printf("DONE %s status %lu error %s\n", name, b.status, b.error ? b.error.description.UTF8String : "none");
    if (gpu_memory) gpu_memory("after");
}

static id<MTLRenderPipelineState> pipeline(id<MTLDevice> d, id<MTLLibrary> l, NSString *v, NSString *f, bool fed, bool blend)
{
    MTLRenderPipelineDescriptor *p = [MTLRenderPipelineDescriptor new];
    p.vertexFunction = [l newFunctionWithName:v];
    p.fragmentFunction = [l newFunctionWithName:f];
    p.colorAttachments[0].pixelFormat = MTLPixelFormatBGRA8Unorm;
    if (blend) {
        p.colorAttachments[0].blendingEnabled = YES;
        p.colorAttachments[0].destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
        p.colorAttachments[0].destinationAlphaBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
    }
    if (fed) {
        MTLVertexDescriptor *m = [MTLVertexDescriptor new];
        m.attributes[0].format = MTLVertexFormatFloat2;
        m.attributes[1].format = MTLVertexFormatFloat4;
        m.attributes[1].offset = 8;
        m.layouts[0].stride = 24;
        p.vertexDescriptor = m;
    }
    NSError *e;
    id<MTLRenderPipelineState> s = [d newRenderPipelineStateWithDescriptor:p error:&e];
    printf("pipeline %s %s: %s\n", v.UTF8String, f.UTF8String, s ? "ok" : e.description.UTF8String);
    return s;
}

static void pixels(id<MTLTexture> t, const char *name)
{
    unsigned p[4];
    unsigned long x[] = {1, 32, 62, 8}, y[] = {1, 32, 1, 56};
    for (int i = 0; i < 4; i++) [t getBytes:p + i bytesPerRow:256 fromRegion:MTLRegionMake2D(x[i], y[i], 1, 1) mipmapLevel:0];
    printf("PIXELS %s %08x %08x %08x %08x\n", name, p[0], p[1], p[2], p[3]);
}

static void classes(const char *name)
{
    CFStringRef s = CFStringCreateWithCString(nullptr, name, kCFStringEncodingUTF8);
    printf("classes");
    for (; s; s = IOObjectCopySuperclassForClass(s)) printf(" %s", CFStringGetCStringPtr(s, kCFStringEncodingUTF8) ?: "?");
    printf("\n");
}

int main(void)
{
    @autoreleasepool {
        classes("AppleParavirtGPU");
        step("device");
        id<MTLDevice> d = MTLCreateSystemDefaultDevice();
        if (!d) return puts("no device"), 1;
        printf("device %s unified %d working set %llu max buffer %lu threads %lu argument tier %lu\n", d.name.UTF8String, d.hasUnifiedMemory,
               d.recommendedMaxWorkingSetSize, d.maxBufferLength, d.maxThreadsPerThreadgroup.width, d.argumentBuffersSupport);
        for (int i = 1001; i < 5200; i++)
            if ([d supportsFamily:i]) printf("family %d\n", i);

        step("queue");
        id<MTLCommandQueue> q = [d newCommandQueue];

        step("buffers");
        id<MTLBuffer> shared = [d newBufferWithLength:65536 options:MTLResourceStorageModeShared];
        id<MTLBuffer> small = [d newBufferWithLength:256 options:MTLResourceStorageModeShared];
        id<MTLBuffer> hidden = [d newBufferWithLength:65536 options:MTLResourceStorageModePrivate];
        printf("address %llx %llx %llx\n", shared.gpuAddress, small.gpuAddress, hidden.gpuAddress);

        step("textures");
        MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm width:64 height:64 mipmapped:NO];
        td.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
        td.storageMode = MTLStorageModeShared;
        id<MTLTexture> target = [d newTextureWithDescriptor:td];
        td.storageMode = MTLStorageModePrivate;
        id<MTLTexture> offscreen = [d newTextureWithDescriptor:td];
        td.storageMode = MTLStorageModeShared;
        td.usage = MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite;
        td.pixelFormat = MTLPixelFormatRGBA8Unorm;
        id<MTLTexture> painted = [d newTextureWithDescriptor:td];
        printf("textures %d %d %d\n", !!target, !!offscreen, !!painted);

        step("surface");
        IOSurfaceRef surface = IOSurfaceCreate((__bridge CFDictionaryRef)@{(id)kIOSurfaceWidth: @64, (id)kIOSurfaceHeight: @64, (id)kIOSurfaceBytesPerElement: @4, (id)kIOSurfacePixelFormat: @(0x42475241)});
        td.pixelFormat = MTLPixelFormatBGRA8Unorm;
        td.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
        id<MTLTexture> window = [d newTextureWithDescriptor:td iosurface:surface plane:0];
        printf("surface texture %d\n", !!window);

        step("sampler");
        MTLSamplerDescriptor *sd = [MTLSamplerDescriptor new];
        sd.minFilter = sd.magFilter = MTLSamplerMinMagFilterLinear;
        id<MTLSamplerState> sampler = [d newSamplerStateWithDescriptor:sd];
        step("depth state");
        MTLDepthStencilDescriptor *dd = [MTLDepthStencilDescriptor new];
        dd.depthCompareFunction = MTLCompareFunctionLess;
        dd.depthWriteEnabled = YES;
        id<MTLDepthStencilState> depth = [d newDepthStencilStateWithDescriptor:dd];
        step("fence");
        id<MTLFence> fence = [d newFence];
        step("event");
        id<MTLSharedEvent> event = [d newSharedEvent];

        step("library");
        NSError *e;
        id<MTLLibrary> l = [d newLibraryWithSource:SOURCE options:nil error:&e];
        if (!l) return printf("library: %s\n", e.description.UTF8String), 1;
        step("pipeline tri solid");
        id<MTLRenderPipelineState> tri = pipeline(d, l, @"tri", @"solid", false, false);
        step("pipeline fed solid");
        id<MTLRenderPipelineState> fed = pipeline(d, l, @"fed", @"solid", true, true);
        step("pipeline tri textured");
        id<MTLRenderPipelineState> textured = pipeline(d, l, @"tri", @"textured", false, false);
        step("compute pipelines");
        id<MTLComputePipelineState> twice = [d newComputePipelineStateWithFunction:[l newFunctionWithName:@"twice"] error:&e];
        id<MTLComputePipelineState> paint = [d newComputePipelineStateWithFunction:[l newFunctionWithName:@"paint"] error:&e];
        printf("compute %d %d\n", !!twice, !!paint);

        step("blit");
        memset(shared.contents, 0x5a, shared.length);
        id<MTLCommandBuffer> b = [q commandBuffer];
        id<MTLBlitCommandEncoder> blit = [b blitCommandEncoder];
        [blit copyFromBuffer:shared sourceOffset:0 toBuffer:hidden destinationOffset:0 size:65536];
        [blit fillBuffer:small range:NSMakeRange(16, 64) value:7];
        [blit updateFence:fence];
        [blit endEncoding];
        finish(b, "blit");
        printf("filled %02x %02x\n", ((unsigned char *)small.contents)[15], ((unsigned char *)small.contents)[16]);

        step("clear");
        b = [q commandBuffer];
        MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor new];
        rp.colorAttachments[0].texture = target;
        rp.colorAttachments[0].loadAction = MTLLoadActionClear;
        rp.colorAttachments[0].clearColor = MTLClearColorMake(1, 0.5, 0.25, 1);
        rp.colorAttachments[0].storeAction = MTLStoreActionStore;
        [[b renderCommandEncoderWithDescriptor:rp] endEncoding];
        finish(b, "clear");
        pixels(target, "clear");

        step("draw");
        b = [q commandBuffer];
        rp.colorAttachments[0].texture = window;
        id<MTLRenderCommandEncoder> r = [b renderCommandEncoderWithDescriptor:rp];
        float tint[4] = {0, 1, 0, 1};
        [r setRenderPipelineState:tri];
        [r setVertexBytes:tint length:16 atIndex:0];
        [r setScissorRect:(MTLScissorRect){16, 16, 32, 32}];
        [r drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        [r setScissorRect:(MTLScissorRect){0, 0, 64, 64}];
        float corners[] = {-1, -1, 0, 0, 1, 1, 0, -1, 0, 0, 1, 1, -1, 0, 0, 0, 0.5, 0.5, 0, 0, 0, 0, 0.5, 0.5};
        unsigned short order[] = {0, 1, 2, 2, 1, 3};
        memcpy(small.contents, corners, sizeof corners);
        memcpy((char *)small.contents + 128, order, sizeof order);
        [r setRenderPipelineState:fed];
        [r setVertexBuffer:small offset:0 atIndex:0];
        [r setViewport:(MTLViewport){0, 0, 64, 64, 0, 1}];
        [r drawIndexedPrimitives:MTLPrimitiveTypeTriangle indexCount:6 indexType:MTLIndexTypeUInt16 indexBuffer:small indexBufferOffset:128];
        [r endEncoding];
        finish(b, "draw");
        pixels(window, "draw");

        step("compute");
        for (unsigned i = 0; i < 64; i++) ((unsigned *)shared.contents)[i] = i;
        b = [q commandBuffer];
        id<MTLComputeCommandEncoder> c = [b computeCommandEncoder];
        unsigned k = 3;
        [c setComputePipelineState:twice];
        [c setBuffer:shared offset:0 atIndex:0];
        [c setBytes:&k length:4 atIndex:1];
        [c dispatchThreadgroups:MTLSizeMake(4, 1, 1) threadsPerThreadgroup:MTLSizeMake(16, 1, 1)];
        [c setComputePipelineState:paint];
        [c setTexture:painted atIndex:0];
        [c dispatchThreadgroups:MTLSizeMake(8, 8, 1) threadsPerThreadgroup:MTLSizeMake(8, 8, 1)];
        [c endEncoding];
        finish(b, "compute");
        printf("computed %u %u\n", ((unsigned *)shared.contents)[1], ((unsigned *)shared.contents)[63]);
        pixels(painted, "paint");

        step("textured");
        b = [q commandBuffer];
        rp.colorAttachments[0].texture = offscreen;
        r = [b renderCommandEncoderWithDescriptor:rp];
        float white[4] = {1, 1, 1, 1};
        [r setRenderPipelineState:textured];
        [r setDepthStencilState:depth];
        [r setVertexBytes:white length:16 atIndex:0];
        [r setFragmentTexture:painted atIndex:0];
        [r setFragmentSamplerState:sampler atIndex:0];
        [r drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        [r endEncoding];
        blit = [b blitCommandEncoder];
        [blit copyFromTexture:offscreen sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0) sourceSize:MTLSizeMake(64, 64, 1) toTexture:target destinationSlice:0 destinationLevel:0 destinationOrigin:MTLOriginMake(0, 0, 0)];
        [blit endEncoding];
        [b encodeSignalEvent:event value:5];
        finish(b, "textured");
        pixels(target, "textured");
        printf("event %llu\n", event.signaledValue);
        step("end");
    }
}

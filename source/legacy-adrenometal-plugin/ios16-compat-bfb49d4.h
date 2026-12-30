/*
 * (m2v-up) What AdrenoMetal bfb49d4's frontend takes from Metal's iOS 18 headers that the iOS 16.5 SDK has not got, forced in
 * after external/metal2vulkan/ios16-compat.h (-include). Values as Apple's headers define them; the frontend reads the
 * math-mode properties through objc_msgSend, so only the constants are needed.
 */
#pragma once
#ifdef __OBJC__
#import <Metal/Metal.h>
#ifndef __IPHONE_18_0
#define MTLMathModeSafe ((NSInteger)0)
#define MTLMathModeRelaxed ((NSInteger)1)
#define MTLMathModeFast ((NSInteger)2)
#define MTLMathFloatingPointFunctionsFast ((NSInteger)0)
#define MTLMathFloatingPointFunctionsPrecise ((NSInteger)1)
#define MTLTextureUsageShaderAtomic ((MTLTextureUsage)0x0020)
#endif
#endif

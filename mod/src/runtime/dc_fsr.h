/* dc_fsr.h - AMD FSR for the Vulkan raster (28.12.2026; the player: "what is there for AMD cards? it must be an option too"), beside dc_dlss.h.
 *
 * Nothing of AMD's is part of the mod: the two files of their FSR SDK, amd_fidelityfx_loader_vk.dll and amd_fidelityfx_upscaler_vk.dll, are looked for beside the game or in data\fsr, and what
 * is said to them is written down in dc_fsr.cpp. No files - dc_fsr_ready() is 0 and the device and everything else are as without this module.
 * The modes are those of dc_dlss.h (1 - the full size, 2 Quality, 3 Balanced, 4 Performance, 5 Ultra Performance); it runs on cards of any maker. */
#pragma once
#include <vulkan/vulkan.h>
#include "dc_dlss.h"
#ifdef __cplusplus
extern "C" {
#endif

/* before vkCreateDevice. 0 - no files beside the game or DC_FSR=0: nothing to add. 1 - the device is made with what its shaders may use, as AMD's own sample makes it: *n names go into exts, want
 * gets the features of Vulkan 1.0, *first..*last - a chain with ALL the card has of Vulkan 1.1 and 1.2 (structures of single features those two hold may not stand beside them) */
int         dc_fsr_device(VkPhysicalDevice pd, const char** exts, int cap, int* n, VkPhysicalDeviceFeatures* want, void** first, VkBaseOutStructure** last);
int         dc_fsr_init(VkPhysicalDevice pd, VkDevice dev);
int         dc_fsr_ready(void);
const char* dc_fsr_why(void);
int         dc_fsr_state(void);                    /* 1 - ready, 0 - not asked for yet, -1 - no files, -2 - the card, -3 - it did not start */
int         dc_fsr_render_size(int mode, int outW, int outH, int* w, int* h);
/* a network for these sizes takes AMD's library half a second to make (NVIDIA's - thirty milliseconds): it is made on a thread of its own and the last FSR_KEPT of them are kept, the size of the frame goes
 * there and back in play. 1 - it is there and is the one in work now; 0 - on its way (or it cannot be: dc_fsr_ready); -1 - the oldest has to go first: the card idle, then dc_fsr_room() */
int         dc_fsr_soon(int mode, int w, int h, int outW, int outH);
void        dc_fsr_room(void);
int         dc_fsr_none(void);                     /* 1 - none is made and none is on its way */
int         dc_fsr_need(int mode, int w, int h, int outW, int outH);      /* the one in work is of other sizes */
/* color, depth, motion - exactly w x h, in SHADER_READ_ONLY; out - in GENERAL; the rest as in dc_dlss_run; nearK - the depth of a point is nearK / its distance, fovY - of the picture, radians */
int         dc_fsr_run(VkCommandBuffer cb, const DlssImg* color, const DlssImg* depth, const DlssImg* motion, const DlssImg* out, float jx, float jy, int reset, float ms, float nearK, float fovY);
void        dc_fsr_free(void);                     /* all of them; the card must be idle */
void        dc_fsr_sharp(float v);                 /* tests: the sharpening pass, 0..1 */
void        dc_fsr_shutdown(void);

#ifdef __cplusplus
}
#endif

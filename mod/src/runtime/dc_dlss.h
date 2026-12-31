/* dc_dlss.h - NVIDIA DLSS super resolution for the Vulkan raster (24.12.2026).
 *
 * Nothing of NVIDIA's is part of the mod: the headers of their SDK are only read while the game is built on a machine that has them (DC_DLSS_SDK), the network itself is
 * nvngx_dlss.dll beside the game, and what runs it stands in the driver (_nvngx.dll). No headers, no file, another card, an old driver - dc_dlss_ready() is 0 and everything
 * is as without this module. */
#pragma once
#include <vulkan/vulkan.h>
#ifdef __cplusplus
extern "C" {
#endif

enum { DLSS_OFF = 0, DLSS_DLAA, DLSS_QUALITY, DLSS_BALANCED, DLSS_PERFORMANCE, DLSS_ULTRA, DLSS_MODES };

typedef struct DlssImg { VkImage img; VkImageView view; VkFormat fmt; int w, h; } DlssImg;      /* w, h - of the image, not of the part in use */

/* before vkCreateDevice: the device extensions DLSS asks for, only names the card has; 0 - nothing to add (no file, not NVIDIA, no headers) */
int         dc_dlss_device_exts(VkInstance inst, VkPhysicalDevice pd, const char** out, int cap);
int         dc_dlss_init(VkInstance inst, VkPhysicalDevice pd, VkDevice dev);
int         dc_dlss_ready(void);
const char* dc_dlss_why(void);                                                                   /* one line for the log: ready, or why not */
int         dc_dlss_state(void);                                                                 /* the same as a number: 1 - ready, 0 - not asked for yet, -1 - no file, -2 - the card, -3 - the driver */
/* the size the frame is drawn at for this output; 0 - this mode cannot give it */
int         dc_dlss_render_size(int mode, int outW, int outH, int* w, int* h);
/* records into cb (outside a render pass): makes the network for these sizes when they changed; the old one goes only when the card is done with it (the caller waits) */
int         dc_dlss_need(int mode, int w, int h, int outW, int outH);
int         dc_dlss_make(VkCommandBuffer cb, int mode, int w, int h, int outW, int outH);
/* color, depth, motion - in SHADER_READ_ONLY, out - in GENERAL; the motion in points of the drawn frame, from this frame to the one before; jx, jy - the shift of this frame in
 * its points; reset - the frame before is another picture */
int         dc_dlss_run(VkCommandBuffer cb, const DlssImg* color, const DlssImg* depth, const DlssImg* motion, const DlssImg* bias, const DlssImg* out, float jx, float jy, int reset, float ms);
void        dc_dlss_free(void);                                                                  /* the network only; the card must be idle */
void        dc_dlss_shutdown(void);
unsigned long long dc_dlss_vram(void);

#ifdef __cplusplus
}
#endif

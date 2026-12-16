/* TinyUSB settings for Oxi Life's own USB function, included by the SDK's
   tusb_config.h: the audio class, for the synth's USB audio input. One UAC2
   function with an isochronous IN endpoint of up to 49 stereo 16-bit frames
   (196 bytes, 49 words of the USB core's packet memory). Flow control is off:
   fill() decides each packet's size. */
#ifndef TUSB_CONFIG_APP_H
#define TUSB_CONFIG_APP_H

#define CFG_TUD_AUDIO                        1
#define CFG_TUD_AUDIO_ENABLE_EP_IN           1
#define CFG_TUD_AUDIO_EP_IN_FLOW_CONTROL     0
#define CFG_TUD_AUDIO_FUNC_1_EP_IN_SZ_MAX    196
#define CFG_TUD_AUDIO_FUNC_1_EP_IN_SW_BUF_SZ (2 * 196)

#endif

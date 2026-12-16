/* USB Audio Class 2.0 input: the descriptors, the clock requests the
   computer sends, and the per-millisecond packet feed that calls fill().
   Adapted from the E16 SDK (bsp/src/usb_audio.c, Charles Vestal). Like all
   TinyUSB code here it runs in the USB interrupts (priority 6). */
#include "usb_audio.h"

#include <string.h>

#include "tusb.h"
#include "usb.h"

#define ITF_COUNT          2   /* Audio Control, Audio Streaming */
#define EP_AUDIO_IN        0x82
#define ID_INPUT_TERMINAL  1   /* where the samples come from: the synth */
#define ID_OUTPUT_TERMINAL 3   /* USB streaming, towards the computer */
#define ID_CLOCK           4   /* internal fixed clock */
#define TERM_TYPE_SYNTH    0x0713

static const usb_audio_source_t *src;
static volatile bool streaming;

/* A whole millisecond's worth rounded up, plus one for drift. */
static uint16_t max_frames(void) { return (uint16_t)((src->sample_rate + 999) / 1000 + 1); }

static uint16_t descriptor(uint8_t *out, uint8_t itf)
{
    const uint8_t ch = src->channels;
    const uint32_t ch_cfg = ch == 2 ? AUDIO20_CHANNEL_CONFIG_FRONT_LEFT | AUDIO20_CHANNEL_CONFIG_FRONT_RIGHT
                                    : AUDIO20_CHANNEL_CONFIG_NON_PREDEFINED;
    const uint16_t ep_size = (uint16_t)(max_frames() * 2 * ch);

    const uint8_t desc[] = {
        TUD_AUDIO20_DESC_IAD(itf, ITF_COUNT, 0),
        TUD_AUDIO20_DESC_STD_AC(itf, 0, 0),
        TUD_AUDIO20_DESC_CS_AC(0x0200, AUDIO20_FUNC_IO_BOX,
            TUD_AUDIO20_DESC_CLK_SRC_LEN + TUD_AUDIO20_DESC_INPUT_TERM_LEN + TUD_AUDIO20_DESC_OUTPUT_TERM_LEN, 0),
        /* the sample rate can be read, not changed */
        TUD_AUDIO20_DESC_CLK_SRC(ID_CLOCK, AUDIO20_CLOCK_SOURCE_ATT_INT_FIX_CLK,
            AUDIO20_CTRL_R << AUDIO20_CLOCK_SOURCE_CTRL_CLK_FRQ_POS, 0, 0),
        TUD_AUDIO20_DESC_INPUT_TERM(ID_INPUT_TERMINAL, TERM_TYPE_SYNTH, 0, ID_CLOCK, ch, ch_cfg, 0, 0, 0),
        TUD_AUDIO20_DESC_OUTPUT_TERM(ID_OUTPUT_TERMINAL, AUDIO_TERM_TYPE_USB_STREAMING, 0, ID_INPUT_TERMINAL,
            ID_CLOCK, 0, 0),
        /* alternate setting 0 has no endpoint; the computer picks 1 to record */
        TUD_AUDIO20_DESC_STD_AS_INT((uint8_t)(itf + 1), 0, 0, 0),
        TUD_AUDIO20_DESC_STD_AS_INT((uint8_t)(itf + 1), 1, 1, 0),
        TUD_AUDIO20_DESC_CS_AS_INT(ID_OUTPUT_TERMINAL, AUDIO20_CTRL_NONE, AUDIO20_FORMAT_TYPE_I,
            AUDIO20_DATA_FORMAT_TYPE_I_PCM, ch, ch_cfg, 0),
        TUD_AUDIO20_DESC_TYPE_I_FORMAT(2, 16),
        TUD_AUDIO20_DESC_STD_AS_ISO_EP(EP_AUDIO_IN,
            (uint8_t)(TUSB_XFER_ISOCHRONOUS | TUSB_ISO_EP_ATT_ASYNCHRONOUS | TUSB_ISO_EP_ATT_DATA), ep_size, 1),
        TUD_AUDIO20_DESC_CS_AS_ISO_EP(AUDIO20_CS_AS_ISO_DATA_EP_ATT_NON_MAX_PACKETS_OK, AUDIO20_CTRL_NONE,
            AUDIO20_CS_AS_ISO_DATA_EP_LOCK_DELAY_UNIT_UNDEFINED, 0),
    };
    if (out) memcpy(out, desc, sizeof(desc));
    return sizeof(desc);
}

static void mounted(bool on)
{
    (void)on;
    streaming = false;   /* a new configuration starts every interface at alternate setting 0 */
}

/* TinyUSB's own audio class driver, given to the SDK as this function's. */
static const usbd_class_driver_t driver = {
    .name = "AUDIO",
    .init = audiod_init,
    .deinit = audiod_deinit,
    .reset = audiod_reset,
    .open = audiod_open,
    .control_xfer_cb = audiod_control_xfer_cb,
    .xfer_cb = audiod_xfer_cb,
    .xfer_isr = audiod_xfer_isr,
    .sof = audiod_sof_isr,
};

static const usb_function_t function = {
    .descriptor = descriptor,
    .interfaces = ITF_COUNT,
    .iad = true,
    .driver = &driver,
    .service = NULL,
    .mounted = mounted,
};

bool usb_audio_add(const usb_audio_source_t *source)
{
    if (!source || !source->fill || source->channels < 1 || source->channels > 2) return false;
    src = source;
    return usb_add_function(&function);
}

bool usb_audio_streaming(void)
{
    return src && streaming && tud_audio_mounted() && !tud_suspended();
}

/* --- streaming ----------------------------------------------------------- */

bool tud_audio_set_itf_cb(uint8_t rhport, tusb_control_request_t const *p_request)
{
    (void)rhport;
    streaming = TU_U16_LOW(p_request->wValue) != 0;   /* the alternate setting */
    return true;
}

bool tud_audio_set_itf_close_ep_cb(uint8_t rhport, tusb_control_request_t const *p_request)
{
    (void)rhport;
    (void)p_request;
    streaming = false;
    return true;
}

/* A packet went out: queue the one after the next. With flow control off,
   TinyUSB sends exactly what is queued, so each fill() is one packet. */
bool tud_audio_tx_done_isr(uint8_t rhport, uint16_t n_bytes_sent, uint8_t func_id, uint8_t ep_in,
                           uint8_t cur_alt_setting)
{
    (void)rhport;
    (void)n_bytes_sent;
    (void)func_id;
    (void)ep_in;
    (void)cur_alt_setting;
    static int16_t buf[CFG_TUD_AUDIO_FUNC_1_EP_IN_SZ_MAX / 2];
    if (!src) return true;
    uint16_t max = max_frames();
    uint16_t frames = src->fill(buf, max);
    if (frames > max) frames = max;
    if (frames == 0) {
        frames = (uint16_t)(src->sample_rate / 1000);
        memset(buf, 0, (size_t)frames * src->channels * sizeof(int16_t));
    }
    tud_audio_write(buf, (uint16_t)(frames * src->channels * sizeof(int16_t)));
    return true;
}

/* --- class requests: only the clock's ------------------------------------ */

bool tud_audio_get_req_entity_cb(uint8_t rhport, tusb_control_request_t const *p_request)
{
    const uint8_t entity = TU_U16_HIGH(p_request->wIndex);
    const uint8_t control = TU_U16_HIGH(p_request->wValue);
    if (!src || entity != ID_CLOCK) return false;
    if (control == AUDIO20_CS_CTRL_SAM_FREQ) {
        if (p_request->bRequest == AUDIO20_CS_REQ_CUR) {
            audio20_control_cur_4_t cur = { .bCur = (int32_t)src->sample_rate };
            return tud_audio_buffer_and_schedule_control_xfer(rhport, p_request, &cur, sizeof(cur));
        }
        if (p_request->bRequest == AUDIO20_CS_REQ_RANGE) {
            audio20_control_range_4_n_t(1) range = {
                .wNumSubRanges = 1,
                .subrange[0] = { .bMin = (int32_t)src->sample_rate, .bMax = (int32_t)src->sample_rate, .bRes = 0 },
            };
            return tud_audio_buffer_and_schedule_control_xfer(rhport, p_request, &range, sizeof(range));
        }
    } else if (control == AUDIO20_CS_CTRL_CLK_VALID && p_request->bRequest == AUDIO20_CS_REQ_CUR) {
        audio20_control_cur_1_t valid = { .bCur = 1 };
        return tud_audio_buffer_and_schedule_control_xfer(rhport, p_request, &valid, sizeof(valid));
    }
    return false;
}

/* Some computers set the rate even though it is read-only: accept ours. */
bool tud_audio_set_req_entity_cb(uint8_t rhport, tusb_control_request_t const *p_request, uint8_t *buf)
{
    (void)rhport;
    return src && TU_U16_HIGH(p_request->wIndex) == ID_CLOCK &&
           TU_U16_HIGH(p_request->wValue) == AUDIO20_CS_CTRL_SAM_FREQ &&
           p_request->bRequest == AUDIO20_CS_REQ_CUR && p_request->wLength == 4 &&
           tu_unaligned_read32(buf) == src->sample_rate;
}

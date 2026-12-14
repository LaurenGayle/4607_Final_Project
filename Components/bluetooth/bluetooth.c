/*
 * Bluetooth: A2DP sink (receives audio) + AVRCP controller (reads song title).
 */
#include <stdio.h>
#include <string.h>
#include "pico/stdlib.h"
#include "pico/cyw43_arch.h"
#include "btstack.h"
#include "config.h"
#include "app_state.h"
#include "audio.h"
#include "lcd.h"
#include "event_log.h"
#include "bt_bluetooth.h"

/*
 * SBC capabilities we advertise. Only 44.1 kHz is offered so the I2S clock
 * never needs to change (every A2DP source must support 44.1 kHz).
 *   byte 0: sampling freq (0x20 = 44.1k) | channel modes (0x0F = all)
 *   byte 1: block lengths | subbands | allocation methods (0xFF = all)
 *   bytes 2-3: min / max bitpool
 */
static uint8_t sbc_capabilities[] = { 0x2F, 0xFF, 2, 53 };
static uint8_t sbc_configuration[4];
static uint8_t sdp_a2dp_sink_buffer[150];
static uint8_t sdp_avrcp_controller_buffer[200];
static uint8_t sdp_avrcp_target_buffer[150];
static btstack_packet_callback_registration_t hci_event_callback_registration;

static bd_addr_t source_addr;            /* phone / laptop we are connected to */
static uint16_t  avrcp_cid;              /* 0 = no AVRCP connection */
static btstack_timer_source_t avrcp_connect_timer;

/* Which notifications the connected source supports; reset on each AVRCP connection */
static bool supports_track_changed, supports_play_status;

static void request_song_title(void) {
    if (avrcp_cid) avrcp_controller_get_now_playing_info(avrcp_cid);
}

/* Most sources open AVRCP on their own; if this one hasn't, open it ourselves. */
static void avrcp_connect_timeout(btstack_timer_source_t *ts) {
    (void)ts;
    if (bt_connected && avrcp_cid == 0) {
        event_log("[AVRCP] Source did not connect AVRCP, connecting to it\n");
        uint16_t cid;
        if (avrcp_connect(source_addr, &cid)) {
            event_log("[AVRCP] Connect failed\n");
        } else {
            event_log("[AVRCP] Connect started, cid 0x%02x\n", cid);
        }
    }
}

static void a2dp_sink_packet_handler(uint8_t packet_type, uint16_t channel,
                                     uint8_t *packet, uint16_t size) {
    (void)channel;
    (void)size;
    if (packet_type != HCI_EVENT_PACKET) return;
    if (hci_event_packet_get_type(packet) != HCI_EVENT_A2DP_META) return;

    switch (hci_event_a2dp_meta_get_subevent_code(packet)) {
        case A2DP_SUBEVENT_SIGNALING_MEDIA_CODEC_SBC_CONFIGURATION: {
            uint16_t rate = a2dp_subevent_signaling_media_codec_sbc_configuration_get_sampling_frequency(packet);
            event_log("[A2DP] SBC config: %u Hz, %u channel(s), bitpool %u-%u\n", rate,
                   a2dp_subevent_signaling_media_codec_sbc_configuration_get_num_channels(packet),
                   a2dp_subevent_signaling_media_codec_sbc_configuration_get_min_bitpool_value(packet),
                   a2dp_subevent_signaling_media_codec_sbc_configuration_get_max_bitpool_value(packet));
            if (rate != SAMPLE_RATE) {
                event_log("[A2DP] WARNING: expected %d Hz; audio will play at the wrong speed\n", SAMPLE_RATE);
            }
            break;
        }
        case A2DP_SUBEVENT_SIGNALING_MEDIA_CODEC_OTHER_CONFIGURATION:
            event_log("[A2DP] Source chose a non-SBC codec (not supported)\n");
            break;

        case A2DP_SUBEVENT_STREAM_ESTABLISHED: {
            uint8_t status = a2dp_subevent_stream_established_get_status(packet);
            if (status != ERROR_CODE_SUCCESS) {
                event_log("[A2DP] Stream connection failed, status 0x%02x\n", status);
                break;
            }
            a2dp_subevent_stream_established_get_bd_addr(packet, source_addr);
            event_log("[A2DP] Connected to %s\n", bd_addr_to_str(source_addr));
            gap_discoverable_control(0);  /* stop advertising, we are connected */
            bt_connected = true;
            cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, 1);

            btstack_run_loop_remove_timer(&avrcp_connect_timer);
            btstack_run_loop_set_timer_handler(&avrcp_connect_timer, avrcp_connect_timeout);
            btstack_run_loop_set_timer(&avrcp_connect_timer, AVRCP_CONNECT_DELAY_MS);
            btstack_run_loop_add_timer(&avrcp_connect_timer);
            break;
        }
        case A2DP_SUBEVENT_STREAM_STARTED:
            event_log("[A2DP] Stream started - receiving audio\n");
            media_init();
            request_song_title();      /* in case the track-changed event was missed */
            break;

        case A2DP_SUBEVENT_STREAM_SUSPENDED:
            event_log("[A2DP] Stream paused\n");
            audio_stream_pause();
            source_playing = false;  /* corrected by the playback status notification */
            break;

        case A2DP_SUBEVENT_STREAM_RELEASED:
            event_log("[A2DP] Stream released\n");
            audio_stream_stop();
            source_playing = false;  /* corrected by the playback status notification */
            break;

        case A2DP_SUBEVENT_SIGNALING_CONNECTION_RELEASED:
            event_log("[A2DP] Disconnected - waiting for a device\n");
            gap_discoverable_control(1);  /* start advertising again */
            audio_stream_stop();
            bt_connected = false;
            clear_song_title();
            btstack_run_loop_remove_timer(&avrcp_connect_timer);
            cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, 0);
            break;

        default:
            break;
    }
}

/* AVRCP connection events (shared by the controller and target roles) */
static void avrcp_packet_handler(uint8_t packet_type, uint16_t channel,
                                 uint8_t *packet, uint16_t size) {
    (void)channel;
    (void)size;
    if (packet_type != HCI_EVENT_PACKET) return;
    if (hci_event_packet_get_type(packet) != HCI_EVENT_AVRCP_META) return;

    switch (hci_event_avrcp_meta_get_subevent_code(packet)) {
        case AVRCP_SUBEVENT_CONNECTION_ESTABLISHED: {
            uint8_t status = avrcp_subevent_connection_established_get_status(packet);
            if (status != ERROR_CODE_SUCCESS) {
                event_log("[AVRCP] Connection failed, status 0x%02x\n", status);
                avrcp_cid = 0;
                break;
            }
            avrcp_cid = avrcp_subevent_connection_established_get_avrcp_cid(packet);
            event_log("[AVRCP] Connected, cid 0x%02x\n", avrcp_cid);
            source_playing = true;  /* corrected by the playback status notification */
            /* Forget the previous source's capabilities before asking this one */
            supports_track_changed = false;
            supports_play_status   = false;
            /* Ask which notifications the source supports; continues below */
            avrcp_controller_get_supported_events(avrcp_cid);
            break;
        }
        case AVRCP_SUBEVENT_CONNECTION_RELEASED:
            event_log("[AVRCP] Disconnected\n");
            avrcp_cid = 0;
            clear_song_title();
            break;

        default:
            break;
    }
}

/* AVRCP controller: we ask the source for track changes and track info */
static void avrcp_controller_packet_handler(uint8_t packet_type, uint16_t channel,
                                            uint8_t *packet, uint16_t size) {
    (void)channel;
    (void)size;
    if (packet_type != HCI_EVENT_PACKET) return;
    if (hci_event_packet_get_type(packet) != HCI_EVENT_AVRCP_META) return;
    if (avrcp_cid == 0) return;

    switch (hci_event_avrcp_meta_get_subevent_code(packet)) {
        case AVRCP_SUBEVENT_GET_CAPABILITY_EVENT_ID:
          switch (avrcp_subevent_get_capability_event_id_get_event_id(packet)) {
              case AVRCP_NOTIFICATION_EVENT_TRACK_CHANGED:           supports_track_changed = true;   break;
              case AVRCP_NOTIFICATION_EVENT_PLAYBACK_STATUS_CHANGED: supports_play_status   = true;   break;
              default: break;
          }
          break;

        case AVRCP_SUBEVENT_GET_CAPABILITY_EVENT_ID_DONE:
            if (supports_track_changed) avrcp_controller_enable_notification(avrcp_cid, AVRCP_NOTIFICATION_EVENT_TRACK_CHANGED);
            if (supports_play_status)   avrcp_controller_enable_notification(avrcp_cid, AVRCP_NOTIFICATION_EVENT_PLAYBACK_STATUS_CHANGED);
            break;

        case AVRCP_SUBEVENT_NOTIFICATION_PLAYBACK_STATUS_CHANGED:
            source_playing = avrcp_subevent_notification_playback_status_changed_get_play_status(packet)
                             == AVRCP_PLAYBACK_STATUS_PLAYING;
            event_log("[AVRCP] Source is %s\n", source_playing ? "playing" : "paused");
            break;

        case AVRCP_SUBEVENT_NOTIFICATION_TRACK_CHANGED:
            request_song_title();
            break;

        case AVRCP_SUBEVENT_NOW_PLAYING_TITLE_INFO:
            set_song_title(avrcp_subevent_now_playing_title_info_get_value(packet),
                           avrcp_subevent_now_playing_title_info_get_value_len(packet));
            break;

        default:
            break;
    }
}

/* AVRCP target: BTstack requires a handler for this role; we ignore its events */
static void avrcp_target_packet_handler(uint8_t packet_type, uint16_t channel,
                                        uint8_t *packet, uint16_t size) {
    (void)packet_type;
    (void)channel;
    (void)packet;
    (void)size;
}

/* Pairing: accept everything automatically ("Just Works") */
static void hci_packet_handler(uint8_t packet_type, uint16_t channel,
                               uint8_t *packet, uint16_t size) {
    (void)channel;
    (void)size;
    if (packet_type != HCI_EVENT_PACKET) return;
    bd_addr_t addr;

    switch (hci_event_packet_get_type(packet)) {
        case BTSTACK_EVENT_STATE:
            if (btstack_event_state_get_state(packet) == HCI_STATE_WORKING) {
                gap_local_bd_addr(addr);
                event_log("[BT] Ready. Pair with \"Pico Speaker %s\"\n", bd_addr_to_str(addr));
            }
            break;
        case HCI_EVENT_PIN_CODE_REQUEST:   /* legacy pairing: use PIN 0000 */
            hci_event_pin_code_request_get_bd_addr(packet, addr);
            gap_pin_code_response(addr, "0000");
            break;
        case HCI_EVENT_USER_CONFIRMATION_REQUEST:
            hci_event_user_confirmation_request_get_bd_addr(packet, addr);
            gap_ssp_confirmation_response(addr);
            break;
        default:
            break;
    }
}

static void bluetooth_init_locked(void) {
    l2cap_init();
    sdp_init();
    a2dp_sink_init();
    avrcp_init();
    avrcp_controller_init();
    avrcp_target_init();

    /* A2DP sink: receives the audio */
    a2dp_sink_register_packet_handler(&a2dp_sink_packet_handler);
    a2dp_sink_register_media_handler(&handle_media_packet);
    avdtp_stream_endpoint_t *endpoint = a2dp_sink_create_stream_endpoint(
        AVDTP_AUDIO, AVDTP_CODEC_SBC,
        sbc_capabilities, sizeof(sbc_capabilities),
        sbc_configuration, sizeof(sbc_configuration));
    if (!endpoint) panic("Could not create A2DP stream endpoint\n");

    /* AVRCP: reads the song title */
    avrcp_register_packet_handler(&avrcp_packet_handler);
    avrcp_controller_register_packet_handler(&avrcp_controller_packet_handler);
    avrcp_target_register_packet_handler(&avrcp_target_packet_handler);

    /* SDP records so the source sees us as a speaker with media info support */
    memset(sdp_a2dp_sink_buffer, 0, sizeof(sdp_a2dp_sink_buffer));
    a2dp_sink_create_sdp_record(sdp_a2dp_sink_buffer, sdp_create_service_record_handle(),
                                AVDTP_SINK_FEATURE_MASK_SPEAKER, NULL, NULL);
    sdp_register_service(sdp_a2dp_sink_buffer);

    memset(sdp_avrcp_controller_buffer, 0, sizeof(sdp_avrcp_controller_buffer));
    avrcp_controller_create_sdp_record(sdp_avrcp_controller_buffer, sdp_create_service_record_handle(),
                                       1 << AVRCP_CONTROLLER_SUPPORTED_FEATURE_CATEGORY_PLAYER_OR_RECORDER,
                                       NULL, NULL);
    sdp_register_service(sdp_avrcp_controller_buffer);

    memset(sdp_avrcp_target_buffer, 0, sizeof(sdp_avrcp_target_buffer));
    avrcp_target_create_sdp_record(sdp_avrcp_target_buffer, sdp_create_service_record_handle(),
                                   1 << AVRCP_TARGET_SUPPORTED_FEATURE_CATEGORY_MONITOR_OR_AMPLIFIER,
                                   NULL, NULL);
    sdp_register_service(sdp_avrcp_target_buffer);

    gap_set_local_name(DEVICE_NAME);
    gap_set_class_of_device(0x240414);   /* Audio/Video: Loudspeaker */
    gap_ssp_set_io_capability(SSP_IO_CAPABILITY_NO_INPUT_NO_OUTPUT);
    gap_set_default_link_policy_settings(LM_LINK_POLICY_ENABLE_ROLE_SWITCH |
                                         LM_LINK_POLICY_ENABLE_SNIFF_MODE);
    gap_set_allow_role_switch(true);
    gap_discoverable_control(1);
    gap_connectable_control(1);

    hci_event_callback_registration.callback = &hci_packet_handler;
    hci_add_event_handler(&hci_event_callback_registration);

    hci_power_control(HCI_POWER_ON);
}

static void toggle_play_pause_locked(void) {
    if (avrcp_cid == 0) {
        event_log("[AVRCP] Play/pause ignored: not connected\n");
        return;
    }
    if (source_playing) {
        avrcp_controller_pause(avrcp_cid);
        event_log("[AVRCP] Sent pause\n");
    } else {
        avrcp_controller_play(avrcp_cid);
        event_log("[AVRCP] Sent play\n");
    }
    /* Flip right away; the status notification corrects it if the source disagrees */
    source_playing = !source_playing;
}

static void next_track_locked(void) {
    if (avrcp_cid == 0) {
        event_log("[AVRCP] Next track ignored: not connected\n");
        return;
    }
    avrcp_controller_forward(avrcp_cid);
    event_log("[AVRCP] Sent next track\n");
}

static void previous_track_locked(void) {
    if (avrcp_cid == 0) {
        event_log("[AVRCP] Previous track ignored: not connected\n");
        return;
    }
    avrcp_controller_backward(avrcp_cid);
    event_log("[AVRCP] Sent previous track\n");
}

/* ---------------------------------------------------------------------- */
/* Public entry points                                                    */
/*                                                                        */
/* With pico_cyw43_arch_threadsafe_background, BTstack runs from an IRQ   */
/* inside the CYW43 async context. Calls into BTstack from the main loop  */
/* (or another core) must hold that context's lock.                       */
/* ---------------------------------------------------------------------- */

void bluetooth_init(void) {
    async_context_t *ctx = cyw43_arch_async_context();
    async_context_acquire_lock_blocking(ctx);
    bluetooth_init_locked();
    async_context_release_lock(ctx);
}

void bluetooth_toggle_play_pause(void) {
    async_context_t *ctx = cyw43_arch_async_context();
    async_context_acquire_lock_blocking(ctx);
    toggle_play_pause_locked();
    async_context_release_lock(ctx);
}

void bluetooth_next_track(void) {
    async_context_t *ctx = cyw43_arch_async_context();
    async_context_acquire_lock_blocking(ctx);
    next_track_locked();
    async_context_release_lock(ctx);
}

void bluetooth_previous_track(void) {
    async_context_t *ctx = cyw43_arch_async_context();
    async_context_acquire_lock_blocking(ctx);
    previous_track_locked();
    async_context_release_lock(ctx);
}

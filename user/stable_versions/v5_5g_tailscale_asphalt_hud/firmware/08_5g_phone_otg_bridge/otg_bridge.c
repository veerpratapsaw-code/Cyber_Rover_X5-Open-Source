/*
 * ===============================================================================
 * CYBERROVER X5 — 5G PHONE USB-OTG <-> TAILSCALE UDP BRIDGE (TERMUX / ANDROID)
 * ===============================================================================
 * Target: Non-rooted Android 5G Phone running Termux + Termux:API (F-Droid)
 * Supports: Silicon Labs CP210x (0x10C4) & WCH CH340/CH341 (0x1A86) @ 921600 baud
 *
 * Build in Termux:
 *   pkg update && pkg install -y termux-api libusb clang
 *   clang otg_bridge.c -lusb-1.0 -O2 -o otg_bridge
 *
 * Run via termux-usb:
 *   termux-usb -l
 *   termux-usb -r /dev/bus/usb/001/002
 *   termux-usb -e ./otg_bridge /dev/bus/usb/001/002
 * ===============================================================================
 */

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <libusb-1.0/libusb.h>
#include <netinet/in.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#define UDP_LISTEN_PORT  5005
#define TARGET_BAUD      921600

#define VID_SILABS_CP210X 0x10C4
#define VID_WCH_CH340     0x1A86

static volatile sig_atomic_t g_running = 1;
static void handle_sig(int sig) { (void)sig; g_running = 0; }

static uint64_t now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000ULL + (uint64_t)(ts.tv_nsec / 1000000ULL);
}

static int init_cp210x_921600(libusb_device_handle *h, uint16_t iface) {
    int r = libusb_control_transfer(h, 0x41, 0x00, 0x0001, iface, NULL, 0, 1000);
    if (r < 0) return r;

    uint32_t baud = TARGET_BAUD;
    r = libusb_control_transfer(h, 0x41, 0x1E, 0x0000, iface, (unsigned char *)&baud, 4, 1000);
    if (r < 0) return r;

    // 8N1 line coding (0x0800 = 8 data bits, 0 stop (1 bit), 0 parity)
    libusb_control_transfer(h, 0x41, 0x03, 0x0800, iface, NULL, 0, 1000);
    // Keep DTR=0, RTS=0 (de-asserted) so ESP32 auto-reset circuit never resets
    libusb_control_transfer(h, 0x41, 0x07, 0x0300, iface, NULL, 0, 1000);
    return 0;
}

static int init_ch340_921600(libusb_device_handle *h) {
    unsigned char buf[2] = {0};
    int r = libusb_control_transfer(h, 0xC0, 0x5F, 0x0000, 0x0000, buf, 2, 1000);
    if (r < 0) return r;

    r = libusb_control_transfer(h, 0x40, 0xA1, 0x0000, 0x0000, NULL, 0, 1000);
    if (r < 0) return r;

    // 8N1 LCR
    r = libusb_control_transfer(h, 0x40, 0x9A, 0x2518, 0x00C3, NULL, 0, 1000);
    if (r < 0) return r;

    // 921600 baud preset: factor=0xF300, divisor=7|0x80 -> 0xF387
    r = libusb_control_transfer(h, 0x40, 0x9A, 0x1312, 0xF387, NULL, 0, 1000);
    if (r < 0) return r;

    r = libusb_control_transfer(h, 0x40, 0x9A, 0x0F2C, 0x0007, NULL, 0, 1000);
    if (r < 0) return r;

    // De-assert DTR/RTS (active-low bits = 1) so ESP32 stays in normal run mode
    libusb_control_transfer(h, 0x40, 0xA4, 0x00FF, 0x0000, NULL, 0, 1000);
    return 0;
}

static int find_bulk_endpoints(libusb_device *dev, uint8_t *iface_out, uint8_t *ep_in, uint8_t *ep_out) {
    struct libusb_config_descriptor *cfg = NULL;
    if (libusb_get_active_config_descriptor(dev, &cfg) != 0 || !cfg) return -1;

    int found = -1;
    for (int i = 0; i < cfg->bNumInterfaces && found < 0; i++) {
        const struct libusb_interface *itf = &cfg->interface[i];
        for (int a = 0; a < itf->num_altsetting && found < 0; a++) {
            const struct libusb_interface_descriptor *alt = &itf->altsetting[a];
            uint8_t in_ep = 0, out_ep = 0;
            for (int e = 0; e < alt->bNumEndpoints; e++) {
                const struct libusb_endpoint_descriptor *ep = &alt->endpoint[e];
                if ((ep->bmAttributes & LIBUSB_TRANSFER_TYPE_MASK) == LIBUSB_TRANSFER_TYPE_BULK) {
                    if (ep->bEndpointAddress & LIBUSB_ENDPOINT_IN) in_ep = ep->bEndpointAddress;
                    else out_ep = ep->bEndpointAddress;
                }
            }
            if (in_ep && out_ep) {
                *iface_out = alt->bInterfaceNumber;
                *ep_in = in_ep;
                *ep_out = out_ep;
                found = 0;
            }
        }
    }
    libusb_free_config_descriptor(cfg);
    return found;
}

int main(int argc, char **argv) {
    if (argc < 2) {
        fprintf(stderr, "Usage: termux-usb -e %s /dev/bus/usb/...\n", argv[0]);
        return 1;
    }

    int fd = -1;
    if (sscanf(argv[argc - 1], "%d", &fd) != 1 || fd < 0) {
        fprintf(stderr, "[ERROR] Invalid USB file descriptor argument.\n");
        return 1;
    }

    signal(SIGINT, handle_sig);
    signal(SIGTERM, handle_sig);

    libusb_context *ctx = NULL;
    libusb_device_handle *handle = NULL;
    libusb_set_option(NULL, LIBUSB_OPTION_NO_DEVICE_DISCOVERY);
    if (libusb_init(&ctx) != 0) {
        fprintf(stderr, "[ERROR] libusb_init failed.\n");
        return 1;
    }

    if (libusb_wrap_sys_device(ctx, (intptr_t)fd, &handle) < 0) {
        fprintf(stderr, "[ERROR] libusb_wrap_sys_device failed (run via termux-usb -e).\n");
        libusb_exit(ctx);
        return 1;
    }

    libusb_device *dev = libusb_get_device(handle);
    struct libusb_device_descriptor desc;
    if (libusb_get_device_descriptor(dev, &desc) != 0) {
        fprintf(stderr, "[ERROR] Cannot read USB device descriptor.\n");
        libusb_close(handle);
        libusb_exit(ctx);
        return 1;
    }

    uint8_t iface = 0, ep_in = 0, ep_out = 0;
    if (find_bulk_endpoints(dev, &iface, &ep_in, &ep_out) != 0) {
        fprintf(stderr, "[ERROR] Could not find bulk IN/OUT endpoints.\n");
        libusb_close(handle);
        libusb_exit(ctx);
        return 1;
    }

    if (libusb_kernel_driver_active(handle, iface) == 1) {
        libusb_detach_kernel_driver(handle, iface);
    }
    if (libusb_claim_interface(handle, iface) < 0) {
        fprintf(stderr, "[ERROR] Cannot claim USB interface %u.\n", iface);
        libusb_close(handle);
        libusb_exit(ctx);
        return 1;
    }

    int init_res = -1;
    const char *chip_name = "UNKNOWN";
    if (desc.idVendor == VID_SILABS_CP210X) {
        chip_name = "CP210x";
        init_res = init_cp210x_921600(handle, iface);
    } else if (desc.idVendor == VID_WCH_CH340) {
        chip_name = "CH340/CH341";
        init_res = init_ch340_921600(handle);
    } else {
        chip_name = "GENERIC_USB_UART";
        init_res = 0;
    }

    if (init_res < 0) {
        fprintf(stderr, "[ERROR] Failed to configure %s at %d baud (%s)\n",
                chip_name, TARGET_BAUD, libusb_error_name(init_res));
        libusb_release_interface(handle, iface);
        libusb_close(handle);
        libusb_exit(ctx);
        return 1;
    }

    int udp_fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (udp_fd < 0) {
        perror("socket");
        return 1;
    }

    int flags = fcntl(udp_fd, F_GETFL, 0);
    fcntl(udp_fd, F_SETFL, flags | O_NONBLOCK);

    struct sockaddr_in bind_addr;
    memset(&bind_addr, 0, sizeof(bind_addr));
    bind_addr.sin_family = AF_INET;
    bind_addr.sin_addr.s_addr = htonl(INADDR_ANY);
    bind_addr.sin_port = htons(UDP_LISTEN_PORT);
    if (bind(udp_fd, (struct sockaddr *)&bind_addr, sizeof(bind_addr)) < 0) {
        perror("bind");
        close(udp_fd);
        return 1;
    }

    printf("==================================================================\n");
    printf("  CYBERROVER X5 — 5G TAILSCALE UDP <-> USB-OTG BRIDGE ACTIVE\n");
    printf("  USB Chip : %s (VID:0x%04x PID:0x%04x) @ %d baud\n",
           chip_name, desc.idVendor, desc.idProduct, TARGET_BAUD);
    printf("  Endpoints: IN=0x%02x OUT=0x%02x | UDP Port: %d\n", ep_in, ep_out, UDP_LISTEN_PORT);
    printf("==================================================================\n");
    fflush(stdout);

    struct sockaddr_in peer_addr;
    socklen_t peer_len = sizeof(peer_addr);
    int has_peer = 0;

    unsigned char udp_buf[128];
    unsigned char usb_rx_buf[512];
    char line_buf[512];
    int line_len = 0;

    uint64_t rx_udp_pkts = 0, tx_usb_bytes = 0, tx_udp_lines = 0;
    uint64_t last_stat_ms = now_ms();

    while (g_running) {
        // 1. Drain all pending UDP packets & forward ONLY the freshest 8-byte frame (zero queue lag!)
        unsigned char latest_frame[8];
        int has_latest = 0;
        for (;;) {
            struct sockaddr_in src;
            socklen_t slen = sizeof(src);
            ssize_t n = recvfrom(udp_fd, udp_buf, sizeof(udp_buf), 0, (struct sockaddr *)&src, &slen);
            if (n < 0) {
                if (errno == EAGAIN || errno == EWOULDBLOCK) break;
                break;
            }
            peer_addr = src;
            peer_len = slen;
            has_peer = 1;
            if (n == 8 && udp_buf[0] == 0xAA && udp_buf[7] == 0x55) {
                memcpy(latest_frame, udp_buf, 8);
                has_latest = 1;
                rx_udp_pkts++;
            } else if (n > 0) {
                int xfer = 0;
                libusb_bulk_transfer(handle, ep_out, udp_buf, (int)n, &xfer, 50);
                tx_usb_bytes += (uint64_t)xfer;
            }
        }

        if (has_latest) {
            int xfer = 0;
            int wr = libusb_bulk_transfer(handle, ep_out, latest_frame, 8, &xfer, 40);
            if (wr == LIBUSB_ERROR_NO_DEVICE) {
                fprintf(stderr, "\n[ERROR] ESP32 USB disconnected!\n");
                break;
            }
            tx_usb_bytes += (uint64_t)xfer;
        }

        // 2. Read telemetry lines from ESP32 USB IN & forward immediately over Tailscale UDP
        int actual = 0;
        int rr = libusb_bulk_transfer(handle, ep_in, usb_rx_buf, sizeof(usb_rx_buf), &actual, 8);
        if (rr == LIBUSB_ERROR_NO_DEVICE) {
            fprintf(stderr, "\n[ERROR] ESP32 USB disconnected!\n");
            break;
        }
        if ((rr == 0 || rr == LIBUSB_ERROR_TIMEOUT) && actual > 0) {
            for (int i = 0; i < actual; i++) {
                char c = (char)usb_rx_buf[i];
                if (c == '\r') continue;
                if (c == '\n') {
                    line_buf[line_len] = '\0';
                    if (line_len > 0 && has_peer && strncmp(line_buf, "STAT:", 5) == 0) {
                        line_buf[line_len] = '\n';
                        sendto(udp_fd, line_buf, (size_t)(line_len + 1), 0,
                               (struct sockaddr *)&peer_addr, peer_len);
                        tx_udp_lines++;
                    }
                    line_len = 0;
                } else if (line_len < (int)sizeof(line_buf) - 2) {
                    line_buf[line_len++] = c;
                } else {
                    line_len = 0;
                }
            }
        }

        uint64_t t = now_ms();
        if (t - last_stat_ms >= 1000) {
            last_stat_ms = t;
            char ip_str[INET_ADDRSTRLEN] = "waiting";
            if (has_peer) inet_ntop(AF_INET, &peer_addr.sin_addr, ip_str, sizeof(ip_str));
            printf("\r[5G OTG] Peer:%-15s | UDP_IN:%llu | USB_TX:%lluB | STAT_OUT:%llu   ",
                   ip_str, (unsigned long long)rx_udp_pkts,
                   (unsigned long long)tx_usb_bytes, (unsigned long long)tx_udp_lines);
            fflush(stdout);
        }
    }

    close(udp_fd);
    libusb_release_interface(handle, iface);
    libusb_close(handle);
    libusb_exit(ctx);
    printf("\n>>> 5G OTG Bridge stopped cleanly.\n");
    return 0;
}

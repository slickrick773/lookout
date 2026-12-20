// The boot picture for a node with a small screen: 160 by 80, RGB565, high byte first
// (tools/make_small_boot_art.py makes it from the handheld's).
#ifdef LOOKOUT_NODE_SCREEN_DC
.section .rodata.boot_art,"a",@progbits
.balign 4
.global boot_art_160x80
boot_art_160x80:
.incbin "art/boot_art_160x80.rgb565"
.if (. - boot_art_160x80) != (160 * 80 * 2)
.error "Unexpected picture size"
.endif
#endif

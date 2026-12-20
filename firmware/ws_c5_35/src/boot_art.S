.section .rodata.boot_art,"a",@progbits
.balign 4
.global boot_art_landscape
boot_art_landscape:
.incbin "art/boot_art_landscape.rgb565"
.if (. - boot_art_landscape) != (480 * 320 * 2)
.error "Unexpected landscape image size"
.endif

.balign 4
.global boot_art_portrait
boot_art_portrait:
.incbin "art/boot_art_portrait.rgb565"
.if (. - boot_art_portrait) != (320 * 480 * 2)
.error "Unexpected portrait image size"
.endif

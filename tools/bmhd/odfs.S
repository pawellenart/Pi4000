/* Pi4000 v1.47: ODFileSystem (68020 build, BSD licence, see
   image/hdd/tools/cd-rom/L/ODFileSystem-LICENSE.txt) inside bmhd.device,
   for CD0 mounted by the driver itself (F11 Drives "CD0 automatic") */
    .section .rodata
    .balign 4
    .globl odfs_hunks
    .globl odfs_end
odfs_hunks:
    .incbin "../../image/hdd/tools/cd-rom/L/ODFileSystem020"
    .balign 4
odfs_end:
    .section .note.GNU-stack,"",%progbits

.section .rdata,"dr"
.balign 4096
.globl image, image_end, tree, tree_end
image:
.incbin "Image"
image_end:
.balign 4096
tree:
.incbin "board.dtb"
tree_end:
.balign 4

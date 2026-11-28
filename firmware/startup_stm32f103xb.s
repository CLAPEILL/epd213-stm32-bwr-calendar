/* startup_stm32f103xb.s -- 最小启动文件, 无需 CMSIS/newlib */
    .syntax unified
    .cpu cortex-m3
    .thumb

    .section .isr_vector,"a",%progbits
    .global g_pfnVectors
g_pfnVectors:
    .word _estack
    .word Reset_Handler
    .word Default_Handler        /* NMI */
    .word HardFault_Handler      /* HardFault -> C 记录故障现场 */
    .rept 11                     /* MemManage .. PendSV (index 4..14) */
    .word Default_Handler
    .endr
    .word SysTick_Handler        /* index 15 */
    .rept 43                     /* IRQ 0..42 */
    .word Default_Handler
    .endr

    .text
    .thumb_func
    .global Reset_Handler
Reset_Handler:
    ldr r0, =_sidata
    ldr r1, =_sdata
    ldr r2, =_edata
    b   2f
1:  ldr r3, [r0], #4
    str r3, [r1], #4
2:  cmp r1, r2
    bcc 1b

    ldr r1, =_sbss
    ldr r2, =_ebss
    movs r3, #0
    b   4f
3:  str r3, [r1], #4
4:  cmp r1, r2
    bcc 3b

    bl  main
5:  b   5b

    .thumb_func
Default_Handler:
    b   Default_Handler

    .weak NMI_Handler
    .thumb_set NMI_Handler, Default_Handler

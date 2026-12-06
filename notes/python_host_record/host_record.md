## python host Bug Record

# 重点问题

1.原来的循环每轮只调用一次 OTA_Protocol_Parse(),解析完后只看最后一帧的 ota_packet,然后调用一次 StateMachine_OneFrameReceived(),
导致只会留下最后一帧的ota_packet

2.main()中用来存放DMA搬运数据的rx_buffer设置过小,低于一帧的最大字节数,导致传输数据不全,导致传START数据时因为字节数少没有异常,而传输DATA
数据时就会丢失大部分数据及帧尾部的CRC32校验

3.(另外提醒)附问题2,DMA是以CIRCULAR模式挂载在rx_buffer上,DMA填满缓冲后,只有NORMAL模式下才能复位状态并回调HAL_UARTEx_RxEventCallback,
所以在CIRCULAR模式下,会覆盖上一轮写的数据,导致数据丢失

# 次要问题

1.HAL_UARTEx_RxEventCallback中将rx_buffer数据写入环形缓冲后没有重新挂载 HAL_UARTEx_RxEventCallback,导致RxState一直停在BUSY_RX

2.bootloader侧的类看门狗监测矩阵超时时间2秒,需要在处理flash擦除操作后TaskMonitor_Feed(),避免软件复位

3.主循环改成内层for(;;):读缓冲->解析一帧->立刻 StateMachine_OneFrameReceived()->若没吃完整段,把uart_tp.rd回退后继续解析,防止丢帧
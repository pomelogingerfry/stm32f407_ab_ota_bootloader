##  CAN通信流程

# 下位机(开发板)流程
1.接收

开启CAN_IT_RX_FIFO0_MSG_PENDING中断,
报文通过CAN过滤器,进入FIFO0,触发回调HAL_CAN_RxFifo0MsgPendingCallback,
回调函数中通过HAL_CAN_GetRxMessage,将帧头信息和数据存入自定义帧结构体,最后push进RingBuf

主函数main方法中while循环调用OTACanPoll->can_core_rx_poll->将RingBuf中的自定义帧结构体pop到独立节点结构体,通过id进行下一步判断:

--->>>if(id前缀==CAN_ID_OTA_PREFIX)->can_on_ota_frame->ota_can_rx_frame->将分片进行拼包:剔除每帧前两字节seq,根据约定每包最后一帧的seq==0xFFFF,当收到最后一帧时,将整包送入OTA_Protocol_Parse

--->>>if(type==CAN_TYPE_DATA)handle_data(node,&f)->重组(reasm_pool)

--->>>else if(type==CAN_TYPE_ACK)handle_ack(node,&f)

2.发送

发送逻辑与上位机大致相同:
如果是心跳或广播->直接send_frame->can_port_send
如果不是就加入tx_pending队列再send_frame->等待handle_ack成功 或 主循环tx_poll超时清除挂起标志

can_port_send->组装帧头信息结构体 ->HAL_CAN_GerTxMailboxesFreeLevel获取空闲发送邮箱数量(循环阻塞,超时返回) ->HAL_CAN_AddTxMessage将帧头和数据交给HAL,放到一个空闲发送邮箱li,返回实际使用的邮箱编号到mailbox
->根据发送邮箱,选择相应的状态掩码->TXOKx:邮箱报文发送成功标志,RQCPx:请求完成标志(发送成功/仲裁丢失,报错)
->循环等待请求完成标志RQCP置1->看TXOK判断是否发送成功->hcan1.Instance->TSR|CAN_TSR_RQCPx,写1清除RQCPx(清除BQCPx,会自动清除同邮箱对应的TXOKx,ALST,TERR;软件写1,硬件清0)


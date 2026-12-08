##  CAN通信流程

# 上位机流程
1.发送
send_packet->if dst==BCAST or type==HEARTBEAT->send_frames->bus_send
             else 写入pending->send_frames->bus_send->等待 ACK->if ok->删除pending
                                                              ->else->重发
2.接收
msg=bus.recv->if msg is not None->handle_rx(bus,msg)

if type==DATA ->handle_data->检查是否为首帧->用src,pkt_seq作为key创建新reasm_pool

->若不是首帧,检查是否有对应的key,填入seq,data,并更新last_tick

->若为最后一帧,删除key对应reasm_pool,并发送ACK_OK


elif type== ACK->handle_ack->若为ACK_OK->删除pkt_seq对应tx_pending

                          ->若为ACK_RETRY->重新发送->send_frames


elif type==HEARTBEAT ->print

3.轮训逻辑

tx_poll:
检测是否超时,超时后检测是否超出重传限制次数,
若超出次数限制->丢弃,删除对应tx_pending
若未超出限制->重传,send_frames

reasm_poll:
检测是否重组超时,超时发送重传请求,并删除对应reasm_pool
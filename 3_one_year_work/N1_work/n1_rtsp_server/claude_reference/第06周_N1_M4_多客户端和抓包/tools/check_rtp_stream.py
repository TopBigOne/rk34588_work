#!/usr/bin/env python3
"""
在 Mac 上检查 N1 服务端发出的 RTP（不依赖 ffmpeg）：自己走一遍 RTSP 握手，收 interleaved 帧，逐包检查
  1. seq 每包 +1（16 位回绕）
  2. 同一帧时间戳相同，相邻帧差固定值（文件源 3000）
  3. 每帧最后一个包 M=1，FU 的 S/E 位成对
  4. 把单 NAL 包 / FU 拼回 NAL，和原文件切出来的 NAL 逐字节比较（给了 --file 时）
用法：
  python3 tools/check_rtp_stream.py rtsp://localhost:8554/aaa.264 --file /path/aaa.264 [--codec h264|h265] [--max-seconds 70]
  模拟发不动的客户端（M4）：--stall-after 2 --stall-seconds 10 = 收 2 秒后停 10 秒不读 socket
  第一个包是不是关键帧（M4 中途加入）：输出里的“第一个 NAL 类型”
"""
import argparse
import socket
import sys
import time


def split_annexb(data):
    nals, i, n = [], 0, len(data)
    starts = []
    while True:
        j = data.find(b'\x00\x00\x01', i)
        if j < 0:
            break
        starts.append(j)
        i = j + 3
    for k, s in enumerate(starts):
        end = starts[k + 1] if k + 1 < len(starts) else n
        nal = data[s + 3:end].rstrip(b'\x00')
        if nal:
            nals.append(nal)
    return nals


def send_request(sock, method, url, cseq, extra=''):
    text = f'{method} {url} RTSP/1.0\r\nCSeq: {cseq}\r\nUser-Agent: check_rtp_stream\r\n{extra}\r\n'
    sock.sendall(text.encode())


def read_response(sock, buf):
    while b'\r\n\r\n' not in buf:
        chunk = sock.recv(65536)
        if not chunk:
            raise RuntimeError('连接被关闭')
        buf += chunk
    head, _, rest = buf.partition(b'\r\n\r\n')
    headers = {}
    lines = head.decode().split('\r\n')
    for line in lines[1:]:
        k, _, v = line.partition(':')
        headers[k.strip().lower()] = v.strip()
    length = int(headers.get('content-length', 0))
    while len(rest) < length:
        rest += sock.recv(65536)
    return lines[0], headers, rest[:length].decode(), rest[length:]


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('url')
    parser.add_argument('--file')
    parser.add_argument('--codec', default='h264')
    parser.add_argument('--max-seconds', type=float, default=70)
    parser.add_argument('--timestamp-step', type=int, default=3000)
    parser.add_argument('--stall-after', type=float, default=-1)
    parser.add_argument('--stall-seconds', type=float, default=0)
    args = parser.parse_args()
    is_h265 = args.codec == 'h265'

    host_port = args.url.split('/')[2]
    host, port = host_port.split(':')
    sock = socket.create_connection((host, int(port)), timeout=10)
    buf = b''
    send_request(sock, 'OPTIONS', args.url, 1)
    status, headers, _, buf = read_response(sock, buf)
    print('OPTIONS ->', status, headers.get('public'))
    send_request(sock, 'DESCRIBE', args.url, 2, 'Accept: application/sdp\r\n')
    status, headers, sdp, buf = read_response(sock, buf)
    print('DESCRIBE ->', status)
    print(sdp)
    base = headers.get('content-base', args.url + '/')
    send_request(sock, 'SETUP', base + 'track0', 3, 'Transport: RTP/AVP/TCP;unicast;interleaved=0-1\r\n')
    status, headers, _, buf = read_response(sock, buf)
    session = headers['session'].split(';')[0]
    print('SETUP ->', status, headers.get('transport'), 'Session', session)
    send_request(sock, 'PLAY', base, 4, f'Session: {session}\r\nRange: npt=0.000-\r\n')
    status, headers, _, buf = read_response(sock, buf)
    print('PLAY ->', status, headers.get('rtp-info'))

    errors = []
    packet_count = fu_count = frame_count = 0
    last_seq = last_ts = None
    frame_ts_list = []
    nals = []
    fu_buffer = None
    frame_has_marker_pending = False
    ssrc_set = set()
    start = time.time()
    sock.settimeout(5)
    has_stalled = False
    first_nal_type = None
    first_packet_time = None
    while time.time() - start < args.max_seconds:
        if args.stall_after >= 0 and not has_stalled and time.time() - start > args.stall_after:
            print(f'停 {args.stall_seconds} 秒不读 socket')
            time.sleep(args.stall_seconds)
            has_stalled = True
        while len(buf) < 4:
            try:
                chunk = sock.recv(1 << 20)
            except socket.timeout:
                chunk = b''
            if not chunk:
                break
            buf += chunk
        if len(buf) < 4:
            break
        if buf[0] != 0x24:
            errors.append(f'不是 $ 开头：{buf[:20]!r}')
            break
        size = (buf[2] << 8) | buf[3]
        while len(buf) < 4 + size:
            chunk = sock.recv(1 << 20)
            if not chunk:
                break
            buf += chunk
        pkt, buf = buf[4:4 + size], buf[4 + size:]
        packet_count += 1
        marker = pkt[1] >> 7
        seq = (pkt[2] << 8) | pkt[3]
        ts = int.from_bytes(pkt[4:8], 'big')
        ssrc_set.add(int.from_bytes(pkt[8:12], 'big'))
        if last_seq is not None and seq != (last_seq + 1) & 0xFFFF:
            errors.append(f'seq 不连续：{last_seq} -> {seq}')
        last_seq = seq
        if last_ts is not None and ts != last_ts and frame_has_marker_pending:
            errors.append(f'时间戳变了但上一帧没有 M=1（包 {packet_count}）')
        if last_ts is None or ts != last_ts:
            frame_ts_list.append(ts)
        last_ts = ts
        payload = pkt[12:]
        nal_type = ((payload[0] >> 1) & 0x3F) if is_h265 else (payload[0] & 0x1F)
        fu_type = 49 if is_h265 else 28
        if first_nal_type is None:
            first_packet_time = time.time() - start
            first_nal_type = nal_type
            if nal_type == fu_type:
                first_nal_type = f'FU 里的 {(payload[2] & 0x3F) if is_h265 else (payload[1] & 0x1F)}'
            print(f'PLAY 后 {first_packet_time:.2f} 秒收到第一个包，第一个 NAL 类型 {first_nal_type}')
        if nal_type == fu_type:
            fu_count += 1
            fu_header = payload[2] if is_h265 else payload[1]
            s_bit, e_bit = fu_header >> 7, (fu_header >> 6) & 1
            data = payload[3:] if is_h265 else payload[2:]
            if s_bit:
                if fu_buffer is not None:
                    errors.append('上一个 FU 没有 E 位就来了新的 S')
                if is_h265:
                    t = fu_header & 0x3F
                    hdr = bytes([(payload[0] & 0x81) | (t << 1), payload[1]])
                else:
                    hdr = bytes([(payload[0] & 0xE0) | (fu_header & 0x1F)])
                fu_buffer = bytearray(hdr)
            elif fu_buffer is None:
                errors.append('FU 中间片前面没有 S')
                continue
            fu_buffer += data
            if e_bit:
                nals.append(bytes(fu_buffer))
                fu_buffer = None
        else:
            nals.append(bytes(payload))
        frame_has_marker_pending = not marker
        if marker:
            frame_count += 1
    elapsed = time.time() - start
    sock.close()

    steps = {}
    for a, b in zip(frame_ts_list, frame_ts_list[1:]):
        d = (b - a) & 0xFFFFFFFF
        steps[d] = steps.get(d, 0) + 1
    print(f'收到 {packet_count} 个包，FU 分片 {fu_count} 个，M=1 的帧 {frame_count} 个，NAL {len(nals)} 个，用时 {elapsed:.2f} 秒')
    print(f'SSRC 个数 {len(ssrc_set)}，相邻帧时间戳差分布（前 5）：{sorted(steps.items(), key=lambda x: -x[1])[:5]}')
    if args.timestamp_step and steps and set(steps) != {args.timestamp_step}:
        errors.append(f'时间戳差不全是 {args.timestamp_step}')
    if args.file:
        original = split_annexb(open(args.file, 'rb').read())
        # 文件末尾多出来的非 VCL NAL 服务端不发，按收到的个数比较
        same = sum(1 for a, b in zip(original, nals) if a == b)
        print(f'和原文件比较：原文件 {len(original)} 个 NAL，收到 {len(nals)} 个，前 {len(nals)} 个里逐字节相同 {same} 个')
        if same != len(nals):
            errors.append('拼回来的 NAL 和原文件不一致')
    if errors:
        print('错误（前 10 条）：')
        for e in errors[:10]:
            print('  ', e)
        sys.exit(1)
    print('全部检查通过')


if __name__ == '__main__':
    main()

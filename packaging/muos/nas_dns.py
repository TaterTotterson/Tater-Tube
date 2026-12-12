"""Resolve configured local NAS names on images without an Avahi NSS module."""

import ipaddress
import socket
import struct
import time


def read_name(packet, offset, visited=None):
    visited = set() if visited is None else visited
    labels = []
    end = None
    while True:
        if offset >= len(packet) or offset in visited or len(visited) > 128:
            raise ValueError('Malformed DNS name')
        visited.add(offset)
        size = packet[offset]
        if size & 0xC0 == 0xC0:
            if offset + 1 >= len(packet):
                raise ValueError('Truncated DNS pointer')
            pointer = ((size & 0x3F) << 8) | packet[offset + 1]
            suffix, _ = read_name(packet, pointer, visited)
            labels.append(suffix)
            end = end or offset + 2
            break
        offset += 1
        if size == 0:
            end = end or offset
            break
        if size > 63 or offset + size > len(packet):
            raise ValueError('Invalid DNS label')
        labels.append(packet[offset:offset + size].decode('ascii'))
        offset += size
    return '.'.join(labels).lower(), end


def ipv4_answers(packet, hostname):
    if len(packet) < 12:
        raise ValueError('Truncated DNS header')
    _, flags, questions, answers, authorities, additional = struct.unpack_from('!6H', packet)
    if not flags & 0x8000 or flags & 0x000F:
        return []
    offset = 12
    for _ in range(questions):
        _, offset = read_name(packet, offset)
        offset += 4
    result = []
    for _ in range(answers + authorities + additional):
        name, offset = read_name(packet, offset)
        if offset + 10 > len(packet):
            raise ValueError('Truncated DNS record')
        kind, cls, _, length = struct.unpack_from('!HHIH', packet, offset)
        offset += 10
        if offset + length > len(packet):
            raise ValueError('Truncated DNS answer')
        if name == hostname.rstrip('.').lower() and kind == 1 and cls & 0x7FFF == 1 and length == 4:
            result.append(socket.inet_ntoa(packet[offset:offset + 4]))
        offset += length
    return result


def resolve_host(hostname):
    try:
        return str(ipaddress.ip_address(hostname))
    except ValueError:
        pass
    try:
        return socket.getaddrinfo(hostname, None, socket.AF_INET, socket.SOCK_STREAM)[0][4][0]
    except socket.gaierror:
        if not hostname.rstrip('.').lower().endswith('.local'):
            raise RuntimeError('RetroNAS hostname cannot be resolved; check its address')
    labels = hostname.rstrip('.').encode('ascii').split(b'.')
    question = b''.join(bytes([len(label)]) + label for label in labels) + b'\0'
    # QU requests a unicast reply. The ephemeral source port also supports
    # legacy unicast mDNS responses without binding a second daemon to 5353.
    query = struct.pack('!6H', 0, 0, 1, 0, 0, 0) + question + struct.pack('!HH', 1, 0x8001)
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as stream:
        stream.setsockopt(socket.IPPROTO_IP, socket.IP_MULTICAST_TTL, 255)
        stream.settimeout(0.4)
        deadline = time.monotonic() + 3
        next_send = 0
        while time.monotonic() < deadline:
            if time.monotonic() >= next_send:
                stream.sendto(query, ('224.0.0.251', 5353))
                next_send = time.monotonic() + 1
            try:
                packet, _ = stream.recvfrom(65535)
                answers = ipv4_answers(packet, hostname)
                if answers:
                    return answers[0]
            except (socket.timeout, ValueError, UnicodeError):
                pass
    raise RuntimeError('RetroNAS local name was not found; use its IP address in settings')

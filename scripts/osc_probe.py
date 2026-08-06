#!/usr/bin/env python3
"""Envoie des commandes OSC à l'arrangeur pour tester TransportFSM
sans passer par l'UI PySide6. Usage: python osc_probe.py start"""
import sys
from pythonosc.udp_client import SimpleUDPClient

HOST, PORT = "rpi1-organ.local", 9000

def main():
    if len(sys.argv) < 2:
        print("Usage: osc_probe.py <start|stop|tempo N|...>")
        return
    client = SimpleUDPClient(HOST, PORT)
    cmd = sys.argv[1]
    if cmd == "start":
        client.send_message("/arrangeur/start", 1)
    elif cmd == "stop":
        client.send_message("/arrangeur/stop", 1)
    elif cmd == "tempo":
        client.send_message("/arrangeur/tempo", int(sys.argv[2]))

if __name__ == "__main__":
    main()

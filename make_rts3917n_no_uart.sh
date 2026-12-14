#!/bin/bash

RTS3917N_NO_UART=1 exec "$(dirname "$0")/make_rts3917n.sh" "$@"

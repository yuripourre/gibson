#!/bin/sh
# Stands in for ssh in the tests: no network, no keys. It takes the arguments Gibson gives ssh
# and runs the bridge sshd would run on the other computer, against the socket of the Gibson
# the port names (GIBSON_TEST_SOCKETS/<port>.sock), as the login does: with the origin of the
# connection in SSH_CONNECTION. Whatever the remote command says is not run.
port=22
while [ $# -gt 0 ]; do
    case "$1" in
        -p) port=$2; shift 2 ;;
        -o|-l) shift 2 ;;
        --) shift; break ;;
        *) shift ;;
    esac
done
SSH_CONNECTION="127.0.0.1 40000 127.0.0.1 $port"
export SSH_CONNECTION
exec "$GIBSON_TEST_ATTACH" --stdio "$GIBSON_TEST_SOCKETS/$port.sock"

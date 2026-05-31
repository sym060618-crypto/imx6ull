#!/bin/bash

SERVER_IP="127.0.0.1"
SERVER_PORT="9090"

echo "========== TCP TEST START =========="

echo
echo "[1] query initial status"
echo status | nc ${SERVER_IP} ${SERVER_PORT}

echo
echo "[2] send start"
echo start | nc ${SERVER_IP} ${SERVER_PORT}
sleep 1
cat log/device_status.txt

echo
echo "[3] send TEMP:45, should not alarm"
echo TEMP:45 | nc ${SERVER_IP} ${SERVER_PORT}
sleep 1
cat log/device_status.txt

echo
echo "[4] send TEMP:60, should enter ALARM"
echo TEMP:60 | nc ${SERVER_IP} ${SERVER_PORT}
sleep 1
cat log/device_status.txt

echo
echo "[5] send fault, should enter FAULT"
echo fault | nc ${SERVER_IP} ${SERVER_PORT}
sleep 1
cat log/device_status.txt

echo
echo "[6] send reset, should return IDLE"
echo reset | nc ${SERVER_IP} ${SERVER_PORT}
sleep 1
cat log/device_status.txt

echo
echo "[7] query final status"
echo status | nc ${SERVER_IP} ${SERVER_PORT}

echo
echo "========== TCP TEST END =========="

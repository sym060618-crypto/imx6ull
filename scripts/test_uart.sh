#!/bin/bash

UART_TEST_DEV="/tmp/ttyTEST"

echo "========== UART TEST START =========="

if [ ! -e "${UART_TEST_DEV}" ]; then
    echo "ERROR: ${UART_TEST_DEV} not found"
    echo "Please start virtual uart first:"
    echo "socat -d -d pty,raw,echo=0,link=/tmp/ttyIMX6ULL pty,raw,echo=0,link=/tmp/ttyTEST"
    exit 1
fi

echo
echo "[1] send RUN"
echo RUN > ${UART_TEST_DEV}
sleep 1
cat log/device_status.txt

echo
echo "[2] send TEMP:45, should not alarm"
echo TEMP:45 > ${UART_TEST_DEV}
sleep 1
cat log/device_status.txt

echo
echo "[3] send TEMP:60, should enter ALARM"
echo TEMP:60 > ${UART_TEST_DEV}
sleep 1
cat log/device_status.txt

echo
echo "[4] send FAULT, should enter FAULT"
echo FAULT > ${UART_TEST_DEV}
sleep 1
cat log/device_status.txt

echo
echo "[5] send RESET, should return IDLE"
echo RESET > ${UART_TEST_DEV}
sleep 1
cat log/device_status.txt

echo
echo "========== UART TEST END =========="

#!/bin/sh
# Use fix_zlog.sh to ensure zlog logs to /tmp/zlog.

TMP_LOG_DIR="/tmp/zlog"

# Ensure /tmp/zlog exists
/bin/mkdir -p "$TMP_LOG_DIR"

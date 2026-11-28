#!/bin/bash
set -e

WORK_PATH=$1
SCRIPT_DIR=$(readlink -f "$0" | xargs dirname)

# 高亮颜色
RED='\033[0;31m'
GREEN='\033[0;32m'
NC='\033[0m' # No Color

echo "build path:${WORK_PATH}"
echo "script path:${SCRIPT_DIR}"

#-------- 1. gethsmkey --------
echo "=> Running hsm_getpubkeys.py ..."
if ! python3 "${SCRIPT_DIR}/hsm_getpubkeys.py" "${WORK_PATH}"; then
  echo -e "${RED}ERROR: hsm_getpubkeys.py failed!${NC}"
  exit 1
fi
echo -e "${GREEN}SUCCESS: hsm_getpubkeys.py${NC}"

#-------- 2. secure_boot --------
echo "=> Running 'make secure_boot M=1' ..."
if ! make secure_boot M=1; then
  echo -e "${RED}ERROR: 'make secure_boot' failed!${NC}"
  exit 1
fi
echo -e "${GREEN}SUCCESS: secure_boot${NC}"

#-------- 3. hsm pure sign --------
echo "=> Running 'make hsmsign' ..."
if ! make hsmsign; then
  echo -e "${RED}ERROR: 'make hsmsign' failed!${NC}"
  exit 1
fi
echo -e "${GREEN}SUCCESS: hsmsign${NC}"

#-------- 4. pack --------
echo "=> Running 'make pack' ..."
if ! make pack; then
  echo -e "${RED}ERROR: 'make pack' failed!${NC}"
  exit 1
fi
echo -e "${GREEN}SUCCESS: pack${NC}"

echo -e "${GREEN}All steps finished successfully!${NC}"

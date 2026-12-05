#!/bin/sh
# Password is supplied through MINIOS_PASSWORD; nothing secret is stored here.
printf '%s\n' "${MINIOS_PASSWORD:?MINIOS_PASSWORD not set}"

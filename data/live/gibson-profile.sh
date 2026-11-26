# Printed on a login shell: the console entry, and a terminal opened from the desktop.
if [ -z "${PS1-}" ]; then
    return 0
fi

notice=/run/gibson-live-notice
if [ -r "$notice" ]; then
    cat "$notice"
    printf '\n'
fi

cat <<'EOF'
Gibson on this stick:
  gibson-headless status
  gibson-headless pending
  gibson-headless accept <code>
Wi-Fi: nmtui
The GRUB menu asks again at the next boot. Gibson starts the window; Gibson console runs headless.
EOF

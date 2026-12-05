# Device inventory

Your own notes on the devices on the network. Each `*.json` file names one
device (by MAC, or by address) and sets a friendlier name, its vendor, model or
a note. Gibson lays these over what it discovers, so a device that does not
announce its model still gets one — which is what lets a version-based security
check in `../audit/` match it.

These are data, not code: add or edit a file and restart Gibson. Your own files
live in `~/.config/gibson/devices/` (or `~/.local/share/gibson/devices/`); a
file there overrides a shipped one for the same device. Matching a device by its
MAC is best (an address can change); use `address` only for something with a
fixed IP.

```json
{
  "mac": "f8:4e:17:46:0d:37",
  "name": "Living Room TV",
  "vendor": "Sony",
  "model": "KD-50X85J",
  "notes": "bought 2022"
}
```

A field left out keeps whatever Gibson discovered. `model` is the one that
matters most for the checks: set it to the exact model (and, where a check
reads a firmware/software version, Gibson still needs to read that version from
the device or you to confirm it — a check whose version it cannot read reports
as unverified).

## Icons

A `*.ini` file in this folder says which 3D model a kind of device stands as
on the bank. It is not one device: it matches a name, or a kind when no name
did. The first match wins. Files are read in name order, and a word match
(an iPhone) wins over a kind match (any other phone), so `iphone.ini` is the
iPhone and `phone.ini` is the Nokia for every other smartphone. A later folder
(`~/.config/gibson/devices/`) replaces a shipped rule with the same `id`.

```ini
id=iphone
words=iphone
model=icons/devices/iphone.glb
yaw=180
```

`words` is a comma-separated list, matched ignoring case against the device's
name, the model it announces and the name it has in Google Home. `kind` is
`phone`, `tv`, `speaker`, `router`, `computer` or `printer`: what Gibson
already decided the device looks like. A rule with only a kind is the fallback
for that kind. `model` is a path under the data folders, or an absolute path.
`yaw` is degrees about the vertical axis: the iPhone's screen faces the model's
own -Z, and the viewer looks from +Z, so it is turned 180. Left out, it faces +Z.

# Security checks

Each `*.json` file here is one security check that Gibson's **Audit Network for
Exposure** (and per-device **Check This Device**) runs against the devices on
your network. They are data, not code: add, edit or remove a file and restart
Gibson — nothing is compiled.

Your own checks go in `~/.config/gibson/audit/` (or
`~/.local/share/gibson/audit/`); a file there with the same `cve`/`id` as a
shipped one replaces it.

## Shape

The format follows the standards people already use — the **CVE id**, a
**CPE 2.3** name with an NVD-style version range for what is affected, a
**CVSS** score, and references, as a CSAF advisory would. The one Gibson-specific
part is a small, strictly non-destructive `read`.

```json
{
  "cve": "CVE-2023-39780",
  "title": "short description",
  "cvss": { "score": 8.8, "severity": "high", "vector": "CVSS:3.1/..." },
  "references": ["https://nvd.nist.gov/vuln/detail/CVE-2023-39780"],
  "affected": [
    { "cpe": "cpe:2.3:o:asus:rt-ax55_firmware:*:*:*:*:*:*:*:*",
      "versionStartIncluding": "...", "versionEndExcluding": "3.0.0.4.386_51948" }
  ],
  "match": { "kind": "router", "port": [80] },
  "read": { "from": "device-field", "field": "software", "extract": "([0-9][0-9._]+)" },
  "when": { "equals": "no-auth" },
  "advice": "what to do",
  "manual": "where to look when the version can't be read from outside"
}
```

- **`severity`**: `critical`, `high`, `medium`, or `low`. Set it on the check, or
  as `cvss.severity`. A CVSS score with no word is read as critical from 9.0,
  high from 7.0, medium from 4.0, and low below that. A check with neither is
  **medium**.
- **`affected`** (CVE checks): the device must match one entry's CPE vendor and
  product (matched loosely against what the device reports), and, once a version
  is read, fall in the range. No range means the product is affected at any
  version. Omit `affected` for an exposure/config check (ADB, telnet…).
- **`match`**: extra gates — `kind` (speaker/tv/router/phone/computer/printer)
  and `port`(s) that must be open.
- **`read.from`** is a fixed menu, each a non-destructive read — **it can never
  send a payload**:
  - `port-open` — is `port` open.
  - `banner` — the greeting on `port`.
  - `http` — a plain GET of `path` on `port`, the whole response.
  - `adb-state` — `no-auth` / `open` from the ADB handshake (no auth key sent).
  - `web-no-login` — `yes` when a page on `port` has no sign of a login.
  - `device-field` — `model`/`software`/`vendor`/`name` Gibson already read.
  - `manual` — reads nothing; the check is reported **unverified** with `manual`.
  - `extract` is an optional regex; group 1 (else the whole match) is the value.
- **`when`** (exposure checks): `present` / `absent` / `equals` / `contains` /
  `matches`. CVE checks with `affected` use the version range instead.

A check can only ever read these facts. It cannot log in, send a password, or
send an exploit. Gibson reports a device as **exposed** (red) or **unverified**,
never as safe.

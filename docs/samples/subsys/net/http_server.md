# Networking: HTTP Server

This sample serves a page over HTTP on port 80 and over HTTPS on port 443, for
IPv4 and IPv6, one connection at a time on a thread of its own. The page tells
the uptime and how many pages were served. Other paths get 404 Not Found, and
methods other than `GET` and `HEAD` 405 Method Not Allowed.

HTTPS uses the certificate for `pebbleos.local` and its key in the sample's
directory, `cert.pem` and `key.pem`, built into the firmware. They were made
for the sample only, and anyone has the key. From a host plugged in, with the
addresses `net ipv4` and `net ipv6` show:

```shell
curl http://169.254.x.y/
curl --cacert cert.pem --resolve pebbleos.local:443:169.254.x.y https://pebbleos.local/
curl --cacert cert.pem --connect-to 'pebbleos.local:443:[fe80::…%en7]:443' https://pebbleos.local/
```

A sample certificate is made with:

```shell
openssl req -x509 -newkey ec -pkeyopt ec_paramgen_curve:prime256v1 -nodes \
  -keyout key.pem -out cert.pem -days 36500 -subj /CN=pebbleos.local \
  -addext subjectAltName=DNS:pebbleos.local -addext basicConstraints=critical,CA:FALSE
```

```{pebbleos-sample}
:path: samples/subsys/net/http_server
:sources: src/main.c
:output:
```

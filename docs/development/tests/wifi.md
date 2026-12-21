# Wi-Fi tests

The Wi-Fi tests run the station, the network stack on the supplicant and the
Wi-Fi class, as a native build on a radio of the Linux `mac80211_hwsim`
module, and join access points that `hostapd` plays on other radios. They
live in `tests/conformance/wifi/`, written in Python with
[pytest](https://docs.pytest.org).

## Running them

The tests need Linux with `mac80211_hwsim`, loaded without radios of its
own, and run in a container with a network of its own:

```shell
sudo modprobe mac80211_hwsim radios=0
tests/conformance/wifi/run.sh
```

On another system, run them in a Linux virtual machine whose kernel has the
module, with Docker in it. The script builds the container's image, then
builds `samples/subsys/net/wifi` for `native` with the address and undefined
behaviour sanitizers, and runs pytest; arguments go to pytest, such as
`-k wpa3` or `-x`. The build is kept in a Docker volume between runs.

## How they work

Each test makes the radios it needs over the generic netlink interface of
the module, in the container's network namespace, so that they only hear
each other and go away with the test. One radio is the station's, given to
the native build with its `-w` option (see
{doc}`../emulation/native_simulator`), which the `net wifi` commands of its
shell drive. The others each run `hostapd`, with the configuration a test
gives, and the first access point also `dnsmasq`, serving DHCP on
`192.0.2.0/24` from `192.0.2.1`. A test joins a network, takes an address
and pings the access point, and reads the state of the station with
`net wifi status`.

They cover scans; open, WPA2, WPA3 and Enhanced Open networks, and WPA3
transition networks either way; a wrong passphrase and a missing network;
hidden networks, picking an access point or a channel, and the 5 GHz band;
reconnecting after the access point drops the station and noticing it is
gone; moving to the access point a BSS transition request names; the signal
threshold; saved networks, joined on demand and on start; another MAC
address; and the country.

The radios report a fixed signal, as strong at every access point.

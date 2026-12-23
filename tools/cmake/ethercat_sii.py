# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

"""EtherCAT device description: SII EEPROM content and ESI file.

Builds the SII image an EtherCAT slave controller loads from its EEPROM
(ETG.2010) and the ESI XML file masters configure the device from, out of
the layout of the device: identity, mailbox and process data SyncManagers,
mailbox protocols and PDOs.
"""

import struct
from dataclasses import dataclass, field
from xml.sax.saxutils import escape

RAM_START = 0x1000

MBX_COE = 0x04

CAT_STRINGS = 10
CAT_GENERAL = 30
CAT_FMMU = 40
CAT_SYNCM = 41
CAT_TXPDO = 50
CAT_RXPDO = 51
CAT_END = 0xFFFF

FMMU_OUTPUTS = 1
FMMU_INPUTS = 2
FMMU_MBX_STATE = 3

SM_MBX_OUT = 1
SM_MBX_IN = 2
SM_OUTPUTS = 3
SM_INPUTS = 4

SM_CONTROL = {
    SM_MBX_OUT: 0x26,
    SM_MBX_IN: 0x22,
    SM_OUTPUTS: 0x64,
    SM_INPUTS: 0x20,
}

# CoE details: SDO, PDO assignment, PDO configuration
COE_DETAILS = 0x01 | 0x04 | 0x08

# Words 0-4 of the configuration area: PDI control and ESC configuration, PDI
# configuration and SYNC/LATCH configuration, SYNC pulse length, extended PDI
# configuration, station alias. SPI PDI, both SYNC signals push-pull active
# high outputs mapped to the AL event request register, 10 us pulses.
CONFIG_SPI = (0x0080, 0xEE00, 0x03E8, 0x0000, 0x0000)

# Bytes of SII per kbit of EEPROM
KBIT = 128


@dataclass
class PdoEntry:
    index: int
    sub: int
    bits: int
    name: str
    type_name: str
    data_type: int


@dataclass
class Pdo:
    index: int
    name: str
    sm: int
    entries: list = field(default_factory=list)


@dataclass
class Device:
    name: str
    vendor_id: int
    product_code: int
    revision: int
    serial: int = 0
    vendor_name: str = ""
    group: str = "PebbleOS"
    mbx_size: int = 128
    outputs_max: int = 64
    inputs_max: int = 64
    mbx_protocols: int = MBX_COE
    coe_details: int = COE_DETAILS
    config: tuple = CONFIG_SPI
    eeprom_kbit: int = 32
    dc: bool = True
    rxpdos: list = field(default_factory=list)
    txpdos: list = field(default_factory=list)

    @property
    def mbx_out_start(self):
        return RAM_START

    @property
    def mbx_in_start(self):
        return RAM_START + self.mbx_size

    @property
    def pd_out_start(self):
        return RAM_START + 2 * self.mbx_size

    @property
    def pd_in_start(self):
        # Three buffers each
        return self.pd_out_start + 3 * self.outputs_max

    def assigned(self, pdos):
        return sum(e.bits for p in pdos for e in p.entries) // 8


def crc8(data):
    crc = 0xFF
    for b in data:
        crc ^= b
        for _ in range(8):
            crc = ((crc << 1) ^ 0x07) & 0xFF if crc & 0x80 else (crc << 1) & 0xFF
    return crc


class Strings:
    def __init__(self):
        self.items = []

    def index(self, s):
        if not s:
            return 0
        if s not in self.items:
            if len(self.items) == 255:
                raise ValueError("more than 255 SII strings")
            self.items.append(s)
        return self.items.index(s) + 1

    def encode(self):
        out = bytes([len(self.items)])
        for s in self.items:
            raw = s.encode("ascii", "replace")[:255]
            out += bytes([len(raw)]) + raw
        return out


def prv_category(kind, data):
    if len(data) % 2:
        data += b"\x00"
    return struct.pack("<HH", kind, len(data) // 2) + data


def prv_pdo_category(dev, pdos, strings):
    out = b""
    for p in pdos:
        out += struct.pack(
            "<HBBBBH", p.index, len(p.entries), p.sm, 0, strings.index(p.name), 0
        )
        for e in p.entries:
            out += struct.pack(
                "<HBBBBH",
                e.index,
                e.sub,
                strings.index(e.name),
                e.data_type,
                e.bits,
                0,
            )
    return out


def prv_sms(dev):
    out_len = dev.assigned(dev.rxpdos)
    in_len = dev.assigned(dev.txpdos)
    return [
        (dev.mbx_out_start, dev.mbx_size, SM_MBX_OUT, 1),
        (dev.mbx_in_start, dev.mbx_size, SM_MBX_IN, 1),
        (dev.pd_out_start, out_len, SM_OUTPUTS, 1 if out_len else 0),
        (dev.pd_in_start, in_len, SM_INPUTS, 1 if in_len else 0),
    ]


def build_sii(dev):
    """SII EEPROM content of @p dev, in bytes."""
    strings = Strings()
    name_idx = strings.index(dev.name)
    group_idx = strings.index(dev.group)

    config = list(dev.config) + [0] * (7 - len(dev.config))
    head = struct.pack("<7H", *config)
    head += struct.pack("<H", crc8(head))
    head += struct.pack(
        "<IIII", dev.vendor_id, dev.product_code, dev.revision, dev.serial
    )
    head += b"\x00" * 8
    # No bootstrap mailbox
    head += struct.pack("<4H", 0, 0, 0, 0)
    head += struct.pack(
        "<4H", dev.mbx_out_start, dev.mbx_size, dev.mbx_in_start, dev.mbx_size
    )
    head += struct.pack("<H", dev.mbx_protocols)
    head += b"\x00" * (0x3E * 2 - len(head))
    head += struct.pack("<HH", dev.eeprom_kbit - 1, 1)

    general = struct.pack(
        "<BBBBBBBBBBBBhBBHH",
        group_idx,
        0,
        name_idx,
        name_idx,
        0,
        dev.coe_details,
        0,
        0,
        0,
        0,
        0,
        0,
        0,
        group_idx,
        0,
        0x0011,
        0,
    )
    general += b"\x00" * (32 - len(general))

    fmmu = bytes([FMMU_OUTPUTS, FMMU_INPUTS, FMMU_MBX_STATE, 0xFF])

    syncm = b""
    for start, length, kind, enable in prv_sms(dev):
        syncm += struct.pack(
            "<HHBBBB", start, length, SM_CONTROL[kind], 0, enable, kind
        )

    txpdo = prv_pdo_category(dev, dev.txpdos, strings)
    rxpdo = prv_pdo_category(dev, dev.rxpdos, strings)

    cats = prv_category(CAT_STRINGS, strings.encode())
    cats += prv_category(CAT_GENERAL, general)
    cats += prv_category(CAT_FMMU, fmmu)
    cats += prv_category(CAT_SYNCM, syncm)
    if txpdo:
        cats += prv_category(CAT_TXPDO, txpdo)
    if rxpdo:
        cats += prv_category(CAT_RXPDO, rxpdo)
    cats += struct.pack("<H", CAT_END)

    sii = head + cats
    if len(sii) > dev.eeprom_kbit * KBIT:
        raise ValueError(
            f"SII of {len(sii)} bytes larger than a {dev.eeprom_kbit} kbit EEPROM"
        )
    return sii


def prv_hex(value, digits):
    return f"#x{value:0{digits}X}"


def prv_pdo_xml(p, kind, sm):
    lines = [
        f'        <{kind} Fixed="0" Sm="{sm}">',
        f"          <Index>{prv_hex(p.index, 4)}</Index>",
        f"          <Name>{escape(p.name)}</Name>",
    ]
    for e in p.entries:
        lines += [
            "          <Entry>",
            f"            <Index>{prv_hex(e.index, 4)}</Index>",
            f"            <SubIndex>{e.sub}</SubIndex>",
            f"            <BitLen>{e.bits}</BitLen>",
            f"            <Name>{escape(e.name)}</Name>",
            f"            <DataType>{e.type_name}</DataType>",
            "          </Entry>",
        ]
    lines.append(f"        </{kind}>")
    return lines


def write_esi(dev, sii):
    """ESI XML file of @p dev, whose SII content is @p sii."""
    config = b"".join(struct.pack("<H", w) for w in dev.config[:7])
    sms = prv_sms(dev)
    sm_names = {
        SM_MBX_OUT: "MBoxOut",
        SM_MBX_IN: "MBoxIn",
        SM_OUTPUTS: "Outputs",
        SM_INPUTS: "Inputs",
    }
    lines = [
        '<?xml version="1.0" encoding="UTF-8"?>',
        '<EtherCATInfo Version="1.6">',
        "  <Vendor>",
        f"    <Id>{prv_hex(dev.vendor_id, 8)}</Id>",
        f"    <Name>{escape(dev.vendor_name)}</Name>",
        "  </Vendor>",
        "  <Descriptions>",
        "    <Groups>",
        "      <Group>",
        f"        <Type>{escape(dev.group)}</Type>",
        f"        <Name>{escape(dev.group)}</Name>",
        "      </Group>",
        "    </Groups>",
        "    <Devices>",
        '      <Device Physics="YY">',
        (
            f'        <Type ProductCode="{prv_hex(dev.product_code, 8)}" '
            f'RevisionNo="{prv_hex(dev.revision, 8)}">{escape(dev.name)}</Type>'
        ),
        f"        <Name>{escape(dev.name)}</Name>",
        f"        <GroupType>{escape(dev.group)}</GroupType>",
        "        <Fmmu>Outputs</Fmmu>",
        "        <Fmmu>Inputs</Fmmu>",
        "        <Fmmu>MBoxState</Fmmu>",
    ]
    for start, length, kind, enable in sms:
        lines.append(
            f'        <Sm DefaultSize="{length}" StartAddress="{prv_hex(start, 4)}" '
            f'ControlByte="{prv_hex(SM_CONTROL[kind], 2)}" Enable="{enable}">'
            f"{sm_names[kind]}</Sm>"
        )
    for p in dev.rxpdos:
        lines += prv_pdo_xml(p, "RxPdo", 2)
    for p in dev.txpdos:
        lines += prv_pdo_xml(p, "TxPdo", 3)
    lines += [
        '        <Mailbox DataLinkLayer="true">',
        (
            '          <CoE SdoInfo="false" PdoAssign="true" PdoConfig="true" '
            'CompleteAccess="false"/>'
        ),
        "        </Mailbox>",
    ]
    if dev.dc:
        lines += [
            "        <Dc>",
            "          <OpMode>",
            "            <Name>FreeRun</Name>",
            "            <Desc>Free run or synchronous to the outputs</Desc>",
            "            <AssignActivate>#x0000</AssignActivate>",
            "          </OpMode>",
            "          <OpMode>",
            "            <Name>DC</Name>",
            "            <Desc>Synchronous to SYNC0</Desc>",
            "            <AssignActivate>#x0300</AssignActivate>",
            '            <CycleTimeSync0 Factor="1">0</CycleTimeSync0>',
            '            <ShiftTimeSync0 Input="0">0</ShiftTimeSync0>',
            "          </OpMode>",
            "        </Dc>",
        ]
    lines += [
        "        <Eeprom>",
        f"          <ByteSize>{dev.eeprom_kbit * KBIT}</ByteSize>",
        f"          <ConfigData>{config.hex().upper()}</ConfigData>",
        "        </Eeprom>",
        "      </Device>",
        "    </Devices>",
        "  </Descriptions>",
        "</EtherCATInfo>",
    ]
    return "\n".join(lines) + "\n"

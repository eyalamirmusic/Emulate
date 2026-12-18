#!/usr/bin/env python3
"""A small two-pass Z80 assembler for the homebrew test programs.

Usage: AsmZ80.py <source.asm> <output.bin> [--size N] [--fill N]

Syntax, one statement a line, ';' starts a comment:
    label:  MNEMONIC operand, operand
    NAME    EQU expression
            ORG expression
            DB  expression or "text", ...
            DW  expression, ...
            DS  count

Expressions are Python integer expressions over numbers (decimal, 0x hex,
0b binary), labels and EQU names, and '$' (the current address). An operand
wholly in parentheses is a memory or port reference: (HL), (BC), (DE), (SP),
(C), (expression). Mnemonics and register names are case-insensitive; labels
are case-sensitive.

The instructions covered are the documented ones without index registers:
loads (8- and 16-bit, through BC/DE/HL and direct addresses, I and R),
arithmetic and logic, INC/DEC, the CB-prefixed rotates, shifts and bit
operations, jumps (JP, JR, DJNZ), calls and returns, RST, PUSH/POP, the block
moves, IN/OUT through (n) and (C), IM 0-2, and the single-byte ones.

The output is the bytes from address 0 up to the highest address assembled,
padded with --fill (default 0) to --size bytes when given.
"""

import argparse
import re
import sys

REGISTERS = {"B": 0, "C": 1, "D": 2, "E": 3, "H": 4, "L": 5, "(HL)": 6, "A": 7}
PAIRS = {"BC": 0, "DE": 1, "HL": 2, "SP": 3}
STACK_PAIRS = {"BC": 0, "DE": 1, "HL": 2, "AF": 3}
CONDITIONS = {"NZ": 0, "Z": 1, "NC": 2, "C": 3, "PO": 4, "PE": 5, "P": 6, "M": 7}
RELATIVE_CONDITIONS = {"NZ": 0, "Z": 1, "NC": 2, "C": 3}

IMPLIED = {
    "NOP": [0x00], "RLCA": [0x07], "RRCA": [0x0F], "RLA": [0x17],
    "RRA": [0x1F], "DAA": [0x27], "CPL": [0x2F], "SCF": [0x37],
    "CCF": [0x3F], "HALT": [0x76], "EXX": [0xD9], "DI": [0xF3],
    "EI": [0xFB], "NEG": [0xED, 0x44], "RETN": [0xED, 0x45],
    "RETI": [0xED, 0x4D], "RRD": [0xED, 0x67], "RLD": [0xED, 0x6F],
    "LDI": [0xED, 0xA0], "CPI": [0xED, 0xA1], "INI": [0xED, 0xA2],
    "OUTI": [0xED, 0xA3], "LDD": [0xED, 0xA8], "CPD": [0xED, 0xA9],
    "IND": [0xED, 0xAA], "OUTD": [0xED, 0xAB], "LDIR": [0xED, 0xB0],
    "CPIR": [0xED, 0xB1], "INIR": [0xED, 0xB2], "OTIR": [0xED, 0xB3],
    "LDDR": [0xED, 0xB8], "CPDR": [0xED, 0xB9], "INDR": [0xED, 0xBA],
    "OTDR": [0xED, 0xBB],
}
ALU = {"ADD": 0, "ADC": 1, "SUB": 2, "SBC": 3, "AND": 4, "XOR": 5, "OR": 6,
       "CP": 7}
SHIFTS = {"RLC": 0, "RRC": 1, "RL": 2, "RR": 3, "SLA": 4, "SRA": 5, "SRL": 7}
BITS = {"BIT": 0x40, "RES": 0x80, "SET": 0xC0}


class AsmError(Exception):
    pass


def split_operands(text):
    operands, current, quoted, depth = [], "", False, 0

    for char in text:
        if char == '"':
            quoted = not quoted
        elif not quoted and char == "(":
            depth += 1
        elif not quoted and char == ")":
            depth -= 1

        if char == "," and not quoted and depth == 0:
            operands.append(current.strip())
            current = ""
        else:
            current += char

    if current.strip():
        operands.append(current.strip())

    return operands


def strip_comment(line):
    quoted = False

    for index, char in enumerate(line):
        if char == '"':
            quoted = not quoted
        elif char == ";" and not quoted:
            return line[:index]

    return line


def is_wrapped(text):
    """True when the whole operand is one parenthesised group."""
    if not (text.startswith("(") and text.endswith(")")):
        return False

    depth = 0

    for index, char in enumerate(text):
        if char == "(":
            depth += 1
        elif char == ")":
            depth -= 1
            if depth == 0 and index != len(text) - 1:
                return False

    return True


class Operand:
    """One operand: a register, a pair, a condition-capable name, an
    indirection through a pair or (C), a memory address or an immediate."""

    def __init__(self, text):
        self.text = text.strip()
        upper = re.sub(r"\s+", "", self.text.upper())
        self.upper = upper
        self.indirect = is_wrapped(self.text)
        self.inner = self.text[1:-1].strip() if self.indirect else self.text

    def register(self):
        return REGISTERS.get(self.upper)

    def is_name(self, *names):
        return self.upper in names

    def is_address(self):
        inner = re.sub(r"\s+", "", self.inner.upper())
        return self.indirect and inner not in ("HL", "BC", "DE", "SP", "C",
                                               "IX", "IY")

    def is_immediate(self):
        return (not self.indirect and self.register() is None
                and self.upper not in PAIRS and self.upper not in STACK_PAIRS
                and self.upper not in ("I", "R", "AF'"))


class Assembler:
    def __init__(self):
        self.symbols = {}
        self.output = {}
        self.address = 0
        self.statement_start = 0
        self.final_pass = False

    def evaluate(self, text):
        expression = re.sub(r"\$(?![0-9A-Fa-f])", "_here_", text)
        names = dict(self.symbols)
        names["_here_"] = self.statement_start

        try:
            return int(eval(expression, {"__builtins__": {}}, names))
        except NameError:
            if self.final_pass:
                raise AsmError(f"undefined symbol in '{text}'")
            return 0
        except Exception as error:
            raise AsmError(f"bad expression '{text}': {error}")

    def emit(self, *values):
        for value in values:
            if self.final_pass:
                if not 0 <= self.address <= 0xFFFF:
                    raise AsmError("address out of range")
                self.output[self.address] = value & 0xFF
            self.address += 1

    def emit8(self, text):
        value = self.evaluate(text)
        if self.final_pass and not -128 <= value <= 255:
            raise AsmError(f"'{text}' does not fit in a byte")
        self.emit(value)

    def emit16(self, text):
        value = self.evaluate(text)
        self.emit(value & 0xFF, (value >> 8) & 0xFF)

    def emit_relative(self, text):
        target = self.evaluate(text)
        offset = target - (self.address + 1)
        if self.final_pass and not -128 <= offset <= 127:
            raise AsmError(f"relative jump to '{text}' is out of range")
        self.emit(offset)

    def load(self, destination, source):
        d, s = Operand(destination), Operand(source)
        dr, sr = d.register(), s.register()

        if dr is not None and sr is not None:
            if dr == 6 and sr == 6:
                raise AsmError("LD (HL),(HL) is HALT")
            self.emit(0x40 | dr << 3 | sr)
        elif dr is not None and s.is_immediate():
            self.emit(0x06 | dr << 3)
            self.emit8(source)
        elif d.is_name("A") and s.is_name("(BC)", "(DE)"):
            self.emit(0x0A if s.upper == "(BC)" else 0x1A)
        elif d.is_name("(BC)", "(DE)") and s.is_name("A"):
            self.emit(0x02 if d.upper == "(BC)" else 0x12)
        elif d.is_name("A") and s.is_address():
            self.emit(0x3A)
            self.emit16(s.inner)
        elif d.is_address() and s.is_name("A"):
            self.emit(0x32)
            self.emit16(d.inner)
        elif d.is_name("A") and s.is_name("I", "R"):
            self.emit(0xED, 0x57 if s.upper == "I" else 0x5F)
        elif d.is_name("I", "R") and s.is_name("A"):
            self.emit(0xED, 0x47 if d.upper == "I" else 0x4F)
        elif d.is_name("SP") and s.is_name("HL"):
            self.emit(0xF9)
        elif d.upper in PAIRS and s.is_address():
            if d.upper == "HL":
                self.emit(0x2A)
            else:
                self.emit(0xED, 0x4B | PAIRS[d.upper] << 4)
            self.emit16(s.inner)
        elif d.is_address() and s.upper in PAIRS:
            if s.upper == "HL":
                self.emit(0x22)
            else:
                self.emit(0xED, 0x43 | PAIRS[s.upper] << 4)
            self.emit16(d.inner)
        elif d.upper in PAIRS and s.is_immediate():
            self.emit(0x01 | PAIRS[d.upper] << 4)
            self.emit16(source)
        else:
            raise AsmError(f"unsupported LD {destination}, {source}")

    def alu(self, op, operands):
        if len(operands) == 2 and Operand(operands[0]).is_name("HL"):
            pair = Operand(operands[1]).upper
            if pair not in PAIRS:
                raise AsmError(f"{op} HL takes a pair")
            if op == "ADD":
                self.emit(0x09 | PAIRS[pair] << 4)
            elif op == "ADC":
                self.emit(0xED, 0x4A | PAIRS[pair] << 4)
            elif op == "SBC":
                self.emit(0xED, 0x42 | PAIRS[pair] << 4)
            else:
                raise AsmError(f"{op} HL is not an instruction")
            return

        if len(operands) == 2:
            if not Operand(operands[0]).is_name("A"):
                raise AsmError(f"{op} takes A as its destination")
            operands = operands[1:]

        if len(operands) != 1:
            raise AsmError(f"{op} takes one source")

        source = Operand(operands[0])
        register = source.register()

        if register is not None:
            self.emit(0x80 | ALU[op] << 3 | register)
        elif source.is_immediate():
            self.emit(0xC6 | ALU[op] << 3)
            self.emit8(operands[0])
        else:
            raise AsmError(f"unsupported {op} {operands[0]}")

    def statement(self, mnemonic, operands):
        op = mnemonic.upper()
        count = len(operands)

        def need(n):
            if count != n:
                raise AsmError(f"{op} takes {n} operand(s)")

        if op == "ORG":
            need(1)
            self.address = self.evaluate(operands[0])
        elif op == "DB":
            for operand in operands:
                if operand.startswith('"') and operand.endswith('"'):
                    self.emit(*operand[1:-1].encode("ascii"))
                else:
                    self.emit8(operand)
        elif op == "DW":
            for operand in operands:
                self.emit16(operand)
        elif op == "DS":
            need(1)
            self.address += self.evaluate(operands[0])
        elif op in IMPLIED:
            need(0)
            self.emit(*IMPLIED[op])
        elif op == "LD":
            need(2)
            self.load(operands[0], operands[1])
        elif op in ("INC", "DEC"):
            need(1)
            target = Operand(operands[0])
            register = target.register()
            if register is not None:
                self.emit((0x04 if op == "INC" else 0x05) | register << 3)
            elif target.upper in PAIRS:
                self.emit((0x03 if op == "INC" else 0x0B) | PAIRS[target.upper] << 4)
            else:
                raise AsmError(f"unsupported {op} {operands[0]}")
        elif op in ALU:
            self.alu(op, operands)
        elif op in SHIFTS:
            need(1)
            register = Operand(operands[0]).register()
            if register is None:
                raise AsmError(f"{op} takes a register")
            self.emit(0xCB, SHIFTS[op] << 3 | register)
        elif op in BITS:
            need(2)
            bit = self.evaluate(operands[0])
            register = Operand(operands[1]).register()
            if register is None or not 0 <= bit <= 7:
                raise AsmError(f"{op} takes a bit 0-7 and a register")
            self.emit(0xCB, BITS[op] | bit << 3 | register)
        elif op == "EX":
            need(2)
            pair = (Operand(operands[0]).upper, Operand(operands[1]).upper)
            codes = {("DE", "HL"): 0xEB, ("AF", "AF'"): 0x08,
                     ("(SP)", "HL"): 0xE3}
            if pair not in codes:
                raise AsmError(f"unsupported EX {operands[0]}, {operands[1]}")
            self.emit(codes[pair])
        elif op in ("PUSH", "POP"):
            need(1)
            pair = Operand(operands[0]).upper
            if pair not in STACK_PAIRS:
                raise AsmError(f"{op} takes BC, DE, HL or AF")
            self.emit((0xC5 if op == "PUSH" else 0xC1) | STACK_PAIRS[pair] << 4)
        elif op == "JP":
            if count == 1 and Operand(operands[0]).is_name("(HL)", "HL"):
                self.emit(0xE9)
            elif count == 1:
                self.emit(0xC3)
                self.emit16(operands[0])
            else:
                need(2)
                condition = self.lookup(CONDITIONS, operands[0], "a condition")
                self.emit(0xC2 | condition << 3)
                self.emit16(operands[1])
        elif op == "JR":
            if count == 1:
                self.emit(0x18)
                self.emit_relative(operands[0])
            else:
                need(2)
                condition = self.lookup(RELATIVE_CONDITIONS, operands[0],
                                        "NZ, Z, NC or C")
                self.emit(0x20 | condition << 3)
                self.emit_relative(operands[1])
        elif op == "DJNZ":
            need(1)
            self.emit(0x10)
            self.emit_relative(operands[0])
        elif op == "CALL":
            if count == 1:
                self.emit(0xCD)
                self.emit16(operands[0])
            else:
                need(2)
                condition = self.lookup(CONDITIONS, operands[0], "a condition")
                self.emit(0xC4 | condition << 3)
                self.emit16(operands[1])
        elif op == "RET":
            if count == 0:
                self.emit(0xC9)
            else:
                need(1)
                condition = self.lookup(CONDITIONS, operands[0], "a condition")
                self.emit(0xC0 | condition << 3)
        elif op == "RST":
            need(1)
            target = self.evaluate(operands[0])
            if target & ~0x38:
                raise AsmError("RST takes 0x00, 0x08, ... 0x38")
            self.emit(0xC7 | target)
        elif op == "IM":
            need(1)
            mode = self.evaluate(operands[0])
            if mode not in (0, 1, 2):
                raise AsmError("IM takes 0, 1 or 2")
            self.emit(0xED, (0x46, 0x56, 0x5E)[mode])
        elif op == "OUT":
            need(2)
            port, source = Operand(operands[0]), Operand(operands[1])
            if port.is_name("(C)"):
                register = source.register()
                if register is None or register == 6:
                    raise AsmError("OUT (C) takes a register")
                self.emit(0xED, 0x41 | register << 3)
            elif port.is_address() and source.is_name("A"):
                self.emit(0xD3)
                self.emit8(port.inner)
            else:
                raise AsmError(f"unsupported OUT {operands[0]}, {operands[1]}")
        elif op == "IN":
            need(2)
            destination, port = Operand(operands[0]), Operand(operands[1])
            if port.is_name("(C)"):
                register = destination.register()
                if register is None or register == 6:
                    raise AsmError("IN r,(C) takes a register")
                self.emit(0xED, 0x40 | register << 3)
            elif port.is_address() and destination.is_name("A"):
                self.emit(0xDB)
                self.emit8(port.inner)
            else:
                raise AsmError(f"unsupported IN {operands[0]}, {operands[1]}")
        else:
            raise AsmError(f"unknown mnemonic '{mnemonic}'")

    @staticmethod
    def lookup(table, name, what):
        key = name.strip().upper()
        if key not in table:
            raise AsmError(f"expected {what}, got '{name}'")
        return table[key]

    def run_pass(self, lines, final_pass):
        self.final_pass = final_pass
        self.address = 0

        for number, raw in enumerate(lines, start=1):
            try:
                self.line(strip_comment(raw).strip())
            except AsmError as error:
                raise AsmError(f"line {number}: {error}") from None

    def line(self, text):
        # '$' is the address of the statement's first byte.
        self.statement_start = self.address

        if not text:
            return

        label = re.match(r"^([A-Za-z_][A-Za-z0-9_]*):\s*(.*)$", text)
        if label:
            self.symbols[label.group(1)] = self.address
            text = label.group(2)
            if not text:
                return

        equate = re.match(r"^([A-Za-z_][A-Za-z0-9_]*)\s+EQU\s+(.+)$", text, re.I)
        if equate:
            self.symbols[equate.group(1)] = self.evaluate(equate.group(2))
            return

        parts = text.split(None, 1)
        operands = split_operands(parts[1]) if len(parts) > 1 else []
        self.statement(parts[0], operands)


def assemble(source):
    lines = source.splitlines()
    assembler = Assembler()
    assembler.run_pass(lines, final_pass=False)
    assembler.output.clear()
    assembler.run_pass(lines, final_pass=True)
    return assembler.output


def main():
    parser = argparse.ArgumentParser(description="Assembles Z80 source.")
    parser.add_argument("source")
    parser.add_argument("output")
    parser.add_argument("--size", type=lambda text: int(text, 0), default=0)
    parser.add_argument("--fill", type=lambda text: int(text, 0), default=0)
    arguments = parser.parse_args()

    with open(arguments.source, encoding="utf-8") as file:
        source = file.read()

    try:
        output = assemble(source)
    except AsmError as error:
        print(f"{arguments.source}: {error}", file=sys.stderr)
        return 1

    end = max(output) + 1 if output else 0
    size = max(end, arguments.size)

    if arguments.size and end > arguments.size:
        print(f"{arguments.source}: {end} bytes do not fit in {arguments.size}",
              file=sys.stderr)
        return 1

    image = bytearray([arguments.fill & 0xFF] * size)
    for address, value in output.items():
        image[address] = value

    with open(arguments.output, "wb") as file:
        file.write(image)

    return 0


if __name__ == "__main__":
    sys.exit(main())

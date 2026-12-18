#!/usr/bin/env python3
"""A small two-pass Intel 8080 assembler for the homebrew test programs.

Usage: Asm8080.py <source.asm> <output.bin> [--size N] [--fill N]

Syntax, one statement a line, ';' starts a comment:
    label:  MNEMONIC operand, operand
    NAME    EQU expression
            ORG expression
            DB  expression or "text", ...
            DW  expression, ...
            DS  count

Expressions are Python integer expressions over numbers (decimal, 0x hex,
0b binary), labels and EQU names, and '$' (the current address). Mnemonics
and register names are case-insensitive; labels are case-sensitive.

The output is the bytes from address 0 up to the highest address assembled,
padded with --fill (default 0) to --size bytes when given.
"""

import argparse
import re
import sys

REGISTERS = {"B": 0, "C": 1, "D": 2, "E": 3, "H": 4, "L": 5, "M": 6, "A": 7}
PAIRS = {"B": 0, "D": 1, "H": 2, "SP": 3}
STACK_PAIRS = {"B": 0, "D": 1, "H": 2, "PSW": 3}
CONDITIONS = {"NZ": 0, "Z": 1, "NC": 2, "C": 3, "PO": 4, "PE": 5, "P": 6, "M": 7}

IMPLIED = {
    "NOP": 0x00, "RLC": 0x07, "RRC": 0x0F, "RAL": 0x17, "RAR": 0x1F,
    "DAA": 0x27, "CMA": 0x2F, "STC": 0x37, "CMC": 0x3F, "HLT": 0x76,
    "RET": 0xC9, "XCHG": 0xEB, "XTHL": 0xE3, "PCHL": 0xE9, "SPHL": 0xF9,
    "DI": 0xF3, "EI": 0xFB,
}
ALU = {"ADD": 0, "ADC": 1, "SUB": 2, "SBB": 3, "ANA": 4, "XRA": 5, "ORA": 6,
       "CMP": 7}
ALU_IMMEDIATE = {"ADI": 0xC6, "ACI": 0xCE, "SUI": 0xD6, "SBI": 0xDE,
                 "ANI": 0xE6, "XRI": 0xEE, "ORI": 0xF6, "CPI": 0xFE}
ADDRESS = {"JMP": 0xC3, "CALL": 0xCD, "LDA": 0x3A, "STA": 0x32, "LHLD": 0x2A,
           "SHLD": 0x22}
PORT = {"IN": 0xDB, "OUT": 0xD3}


class AsmError(Exception):
    pass


def split_operands(text):
    operands, current, quoted = [], "", False

    for char in text:
        if char == '"':
            quoted = not quoted
        if char == "," and not quoted:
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


class Assembler:
    def __init__(self):
        self.symbols = {}
        self.output = {}
        self.address = 0
        self.final_pass = False

    def evaluate(self, text):
        expression = re.sub(r"\$(?![0-9A-Fa-f])", "_here_", text)
        names = dict(self.symbols)
        names["_here_"] = self.address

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

    @staticmethod
    def lookup(table, name, what):
        key = name.upper()
        if key not in table:
            raise AsmError(f"expected {what}, got '{name}'")
        return table[key]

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
            self.emit(IMPLIED[op])
        elif op == "MOV":
            need(2)
            destination = self.lookup(REGISTERS, operands[0], "a register")
            source = self.lookup(REGISTERS, operands[1], "a register")
            if destination == 6 and source == 6:
                raise AsmError("MOV M,M is HLT")
            self.emit(0x40 | destination << 3 | source)
        elif op == "MVI":
            need(2)
            self.emit(0x06 | self.lookup(REGISTERS, operands[0], "a register") << 3)
            self.emit8(operands[1])
        elif op in ("INR", "DCR"):
            need(1)
            base = 0x04 if op == "INR" else 0x05
            self.emit(base | self.lookup(REGISTERS, operands[0], "a register") << 3)
        elif op in ALU:
            need(1)
            register = self.lookup(REGISTERS, operands[0], "a register")
            self.emit(0x80 | ALU[op] << 3 | register)
        elif op in ALU_IMMEDIATE:
            need(1)
            self.emit(ALU_IMMEDIATE[op])
            self.emit8(operands[0])
        elif op == "LXI":
            need(2)
            self.emit(0x01 | self.lookup(PAIRS, operands[0], "a pair") << 4)
            self.emit16(operands[1])
        elif op in ("INX", "DCX", "DAD"):
            need(1)
            base = {"INX": 0x03, "DCX": 0x0B, "DAD": 0x09}[op]
            self.emit(base | self.lookup(PAIRS, operands[0], "a pair") << 4)
        elif op in ("PUSH", "POP"):
            need(1)
            base = 0xC5 if op == "PUSH" else 0xC1
            self.emit(base | self.lookup(STACK_PAIRS, operands[0], "a pair") << 4)
        elif op in ("LDAX", "STAX"):
            need(1)
            pair = self.lookup({"B": 0, "D": 1}, operands[0], "B or D")
            self.emit((0x0A if op == "LDAX" else 0x02) | pair << 4)
        elif op in ADDRESS:
            need(1)
            self.emit(ADDRESS[op])
            self.emit16(operands[0])
        elif op in PORT:
            need(1)
            self.emit(PORT[op])
            self.emit8(operands[0])
        elif op == "RST":
            need(1)
            vector = self.evaluate(operands[0])
            if not 0 <= vector <= 7:
                raise AsmError("RST takes 0 to 7")
            self.emit(0xC7 | vector << 3)
        elif op[0] in "JCR" and op[1:] in CONDITIONS:
            condition = CONDITIONS[op[1:]] << 3
            if op[0] == "R":
                need(0)
                self.emit(0xC0 | condition)
            else:
                need(1)
                self.emit((0xC2 if op[0] == "J" else 0xC4) | condition)
                self.emit16(operands[0])
        else:
            raise AsmError(f"unknown mnemonic '{mnemonic}'")

    def run_pass(self, lines, final_pass):
        self.final_pass = final_pass
        self.address = 0

        for number, raw in enumerate(lines, start=1):
            try:
                self.line(strip_comment(raw).strip())
            except AsmError as error:
                raise AsmError(f"line {number}: {error}") from None

    def line(self, text):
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
    parser = argparse.ArgumentParser(description="Assembles 8080 source.")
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

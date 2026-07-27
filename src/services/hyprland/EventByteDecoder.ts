export class HyprlandEventByteDecoder {
  private readonly decoder = new TextDecoder("utf-8")
  private carry = new Uint8Array()

  push(chunk: Uint8Array): string {
    // GJS does not implement TextDecoder's stream option, so retain only a
    // trailing incomplete UTF-8 sequence between socket reads.
    const bytes = new Uint8Array(this.carry.length + chunk.length)
    bytes.set(this.carry)
    bytes.set(chunk, this.carry.length)

    const carryLength = this.incompleteSuffixLength(bytes)
    const completeLength = bytes.length - carryLength
    this.carry = carryLength > 0
      ? bytes.slice(completeLength)
      : new Uint8Array()
    return this.decoder.decode(bytes.subarray(0, completeLength))
  }

  private incompleteSuffixLength(bytes: Uint8Array): number {
    if (bytes.length === 0) return 0

    let leadIndex = bytes.length - 1
    while (leadIndex >= 0 && this.isContinuation(bytes[leadIndex])) {
      leadIndex -= 1
    }
    if (leadIndex < 0) return 0

    const sequenceLength = this.sequenceLength(bytes[leadIndex])
    if (sequenceLength < 2) return 0
    const available = bytes.length - leadIndex
    return available < sequenceLength ? available : 0
  }

  private isContinuation(byte: number): boolean {
    return byte >= 0x80 && byte <= 0xbf
  }

  private sequenceLength(byte: number): number {
    if (byte >= 0xc2 && byte <= 0xdf) return 2
    if (byte >= 0xe0 && byte <= 0xef) return 3
    if (byte >= 0xf0 && byte <= 0xf4) return 4
    return 1
  }
}

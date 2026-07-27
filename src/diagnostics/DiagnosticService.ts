export type DiagnosticLevel = "debug" | "info" | "warning" | "error"

export interface DiagnosticRecord {
  level: DiagnosticLevel
  code: string
  message: string
  context: Readonly<Record<string, unknown>>
}

export type DiagnosticSink = (record: DiagnosticRecord) => void

const LEVEL_ORDER: Record<DiagnosticLevel, number> = {
  debug: 0,
  info: 1,
  warning: 2,
  error: 3,
}

const SECRET_KEY = /(?:token|secret|password|credential|authorization)/i

function sanitizeValue(key: string, value: unknown): unknown {
  if (SECRET_KEY.test(key)) {
    return "[redacted]"
  }
  if (
    value === null ||
    typeof value === "boolean" ||
    typeof value === "number" ||
    typeof value === "string"
  ) {
    return value
  }
  if (Array.isArray(value)) {
    return value.map((entry) => sanitizeValue(key, entry))
  }
  if (typeof value === "object") {
    return sanitizeContext(value as Record<string, unknown>)
  }
  return String(value)
}

export function sanitizeContext(
  context: Readonly<Record<string, unknown>>,
): Readonly<Record<string, unknown>> {
  return Object.freeze(
    Object.fromEntries(
      Object.entries(context).map(([key, value]) => [
        key,
        sanitizeValue(key, value),
      ]),
    ),
  )
}

export function formatDiagnostic(record: DiagnosticRecord): string {
  const context =
    Object.keys(record.context).length === 0
      ? ""
      : ` ${JSON.stringify(record.context)}`
  return `[hgs] ${record.level.toUpperCase()} ${record.code}: ${record.message}${context}`
}

export class DiagnosticService {
  private minimumLevel: DiagnosticLevel
  private readonly sink: DiagnosticSink

  constructor(
    minimumLevel: DiagnosticLevel = "info",
    sink: DiagnosticSink = (record) => {
      const formatted = formatDiagnostic(record)
      if (record.level === "error" || record.level === "warning") {
        console.error(formatted)
      } else {
        console.log(formatted)
      }
    },
  ) {
    this.minimumLevel = minimumLevel
    this.sink = sink
  }

  setMinimumLevel(level: DiagnosticLevel): void {
    this.minimumLevel = level
  }

  emit(
    level: DiagnosticLevel,
    code: string,
    message: string,
    context: Readonly<Record<string, unknown>> = {},
  ): void {
    if (LEVEL_ORDER[level] < LEVEL_ORDER[this.minimumLevel]) {
      return
    }
    this.sink({
      level,
      code,
      message,
      context: sanitizeContext(context),
    })
  }

  debug(
    code: string,
    message: string,
    context?: Readonly<Record<string, unknown>>,
  ): void {
    this.emit("debug", code, message, context)
  }

  info(
    code: string,
    message: string,
    context?: Readonly<Record<string, unknown>>,
  ): void {
    this.emit("info", code, message, context)
  }

  warning(
    code: string,
    message: string,
    context?: Readonly<Record<string, unknown>>,
  ): void {
    this.emit("warning", code, message, context)
  }

  error(
    code: string,
    message: string,
    context?: Readonly<Record<string, unknown>>,
  ): void {
    this.emit("error", code, message, context)
  }
}

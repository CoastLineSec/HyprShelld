import GLib from "gi://GLib?version=2.0"
import { subprocess } from "ags/process"
import { timeout, type Timer } from "ags/time"

import type {
  CommandOptions,
  CommandResult,
  CommandRunner,
} from "./CommandRunner.ts"

export class AgsCommandRunner implements CommandRunner {
  run(
    argv: readonly string[],
    options: CommandOptions,
  ): Promise<CommandResult> {
    if (argv.length === 0) {
      return Promise.resolve({
        ok: false,
        kind: "spawn-error",
        message: "Command argument vector is empty",
        stdout: "",
        stderr: "",
        exitCode: null,
      })
    }
    if (!GLib.find_program_in_path(argv[0])) {
      return Promise.resolve({
        ok: false,
        kind: "missing-executable",
        message: `${argv[0]} was not found in PATH`,
        stdout: "",
        stderr: "",
        exitCode: null,
      })
    }

    return new Promise((resolve) => {
      let settled = false
      let timer: Timer | null = null
      let unsubscribe: () => void = () => undefined
      const stdout: string[] = []
      const stderr: string[] = []
      let process: ReturnType<typeof subprocess>

      const finish = (result: CommandResult): void => {
        if (settled) {
          return
        }
        settled = true
        timer?.cancel()
        unsubscribe()
        resolve(result)
      }

      try {
        process = subprocess(
          [...argv],
          (line) => stdout.push(line),
          (line) => stderr.push(line),
        )
      } catch (error) {
        finish({
          ok: false,
          kind: "spawn-error",
          message: error instanceof Error ? error.message : String(error),
          stdout: "",
          stderr: "",
          exitCode: null,
        })
        return
      }

      process.connect("exit", (_source, code, signaled) => {
        const out = stdout.join("\n").trim()
        const err = stderr.join("\n").trim()
        if (signaled) {
          finish({
            ok: false,
            kind: options.signal?.cancelled ? "cancelled" : "nonzero-exit",
            message: `Command terminated by signal ${code}`,
            stdout: out,
            stderr: err,
            exitCode: null,
          })
        } else if (code !== 0) {
          finish({
            ok: false,
            kind: "nonzero-exit",
            message: err || `Command exited with status ${code}`,
            stdout: out,
            stderr: err,
            exitCode: code,
          })
        } else {
          finish({ ok: true, stdout: out, stderr: err, exitCode: 0 })
        }
      })

      timer = timeout(Math.max(1, options.timeoutMs), () => {
        process.kill()
        finish({
          ok: false,
          kind: "timeout",
          message: `Command exceeded ${options.timeoutMs} ms`,
          stdout: stdout.join("\n").trim(),
          stderr: stderr.join("\n").trim(),
          exitCode: null,
        })
      })

      unsubscribe =
        options.signal?.subscribe(() => {
          process.kill()
          finish({
            ok: false,
            kind: "cancelled",
            message: "Command was cancelled",
            stdout: stdout.join("\n").trim(),
            stderr: stderr.join("\n").trim(),
            exitCode: null,
          })
        }) ?? (() => undefined)
    })
  }
}

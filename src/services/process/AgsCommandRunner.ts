import GLib from "gi://GLib?version=2.0"
import Gio from "gi://Gio?version=2.0"
import { timeout, type Timer } from "ags/time"

import type {
  CommandOptions,
  CommandResult,
  CommandRunner,
} from "./CommandRunner.ts"

// A found program stays found: the PATH scan is a synchronous filesystem
// walk and the shell runs a command every liveness poll, so positive lookups
// are cached. Negative lookups are never cached — a program installed
// mid-session must be seen — and a spawn failure invalidates its entry so a
// program removed mid-session still reports `missing-executable`.
const resolvedPrograms = new Set<string>()

function programAvailable(name: string): boolean {
  if (resolvedPrograms.has(name)) return true
  if (!GLib.find_program_in_path(name)) return false
  resolvedPrograms.add(name)
  return true
}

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
    if (!programAvailable(argv[0])) {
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
      const cancellable = new Gio.Cancellable()
      let process: Gio.Subprocess | null = null

      const finish = (result: CommandResult): void => {
        if (settled) {
          return
        }
        settled = true
        timer?.cancel()
        unsubscribe()
        resolve(result)
      }

      if (options.signal?.cancelled) {
        finish({
          ok: false,
          kind: "cancelled",
          message: "Command was cancelled",
          stdout: "",
          stderr: "",
          exitCode: null,
        })
        return
      }

      try {
        process = Gio.Subprocess.new(
          [...argv],
          Gio.SubprocessFlags.STDOUT_PIPE |
            Gio.SubprocessFlags.STDERR_PIPE,
        )
      } catch (error) {
        resolvedPrograms.delete(argv[0])
        finish(
          GLib.find_program_in_path(argv[0])
            ? {
                ok: false,
                kind: "spawn-error",
                message:
                  error instanceof Error ? error.message : String(error),
                stdout: "",
                stderr: "",
                exitCode: null,
              }
            : {
                ok: false,
                kind: "missing-executable",
                message: `${argv[0]} was not found in PATH`,
                stdout: "",
                stderr: "",
                exitCode: null,
              },
        )
        return
      }

      timer = timeout(Math.max(1, options.timeoutMs), () => {
        finish({
          ok: false,
          kind: "timeout",
          message: `Command exceeded ${options.timeoutMs} ms`,
          stdout: "",
          stderr: "",
          exitCode: null,
        })
        cancellable.cancel()
        process?.force_exit()
      })

      unsubscribe =
        options.signal?.subscribe(() => {
          finish({
            ok: false,
            kind: "cancelled",
            message: "Command was cancelled",
            stdout: "",
            stderr: "",
            exitCode: null,
          })
          cancellable.cancel()
          process?.force_exit()
        }) ?? (() => undefined)

      process.communicate_utf8_async(
        null,
        cancellable,
        (source, result) => {
          if (settled) {
            try {
              source?.communicate_utf8_finish(result)
            } catch {
              // Cancellation and forced exit are expected after settlement.
            }
            return
          }
          try {
            const [, stdout, stderr] =
              source?.communicate_utf8_finish(result) ?? [false, "", ""]
            const out = stdout.trim()
            const err = stderr.trim()
            if (process?.get_if_signaled()) {
              finish({
                ok: false,
                kind: "nonzero-exit",
                message: `Command terminated by signal ${process.get_term_sig()}`,
                stdout: out,
                stderr: err,
                exitCode: null,
              })
            } else {
              const exitCode = process?.get_exit_status() ?? 1
              if (exitCode !== 0) {
                finish({
                  ok: false,
                  kind: "nonzero-exit",
                  message: err || `Command exited with status ${exitCode}`,
                  stdout: out,
                  stderr: err,
                  exitCode,
                })
              } else {
                finish({
                  ok: true,
                  stdout: out,
                  stderr: err,
                  exitCode: 0,
                })
              }
            }
          } catch (error) {
            finish({
              ok: false,
              kind: "spawn-error",
              message:
                error instanceof Error ? error.message : String(error),
              stdout: "",
              stderr: "",
              exitCode: null,
            })
          }
        },
      )
    })
  }
}

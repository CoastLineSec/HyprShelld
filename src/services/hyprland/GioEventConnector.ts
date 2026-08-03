import Gio from "gi://Gio?version=2.0"
import GLib from "gi://GLib?version=2.0"

import type {
  HyprlandEventConnection,
  HyprlandEventConnectionHandlers,
  HyprlandEventConnector,
} from "./HyprlandEventMonitor.ts"
import { HyprlandEventByteDecoder } from "./EventByteDecoder.ts"

// No keepalive or read-inactivity watchdog on purpose: this is an AF_UNIX
// stream, so a dead peer delivers EOF to the pending read — the half-open
// state that plagues TCP cannot persist here. A compositor that is alive but
// wedged sends no EOF and no events, and no socket-level probe could tell;
// that failure is detected by the hyprctl liveness poll a layer above.
export class GioEventConnector implements HyprlandEventConnector {
  private readonly pending = new Set<Gio.Cancellable>()

  cancelPending(): void {
    for (const cancellable of this.pending) {
      cancellable.cancel()
    }
    this.pending.clear()
  }

  connect(
    socketPath: string,
    handlers: HyprlandEventConnectionHandlers,
  ): Promise<HyprlandEventConnection> {
    return new Promise((resolve, reject) => {
      const client = new Gio.SocketClient()
      const cancellable = new Gio.Cancellable()
      this.pending.add(cancellable)
      const address = Gio.UnixSocketAddress.new(socketPath)

      client.connect_async(address, cancellable, (source, result) => {
        try {
          const connection = source?.connect_finish(result)
          if (!connection) {
            reject(new Error("Hyprland event socket did not return a connection"))
            return
          }

          const input = connection.get_input_stream()
          const decoder = new HyprlandEventByteDecoder()
          let closed = false
          const close = (): void => {
            if (closed) return
            closed = true
            // The cancellable stays registered for the connection's whole
            // life, so cancelPending() can end established reads too — not
            // just connects still in flight.
            this.pending.delete(cancellable)
            cancellable.cancel()
            try {
              connection.close(null)
            } catch {
              // The socket may already be closed by the compositor.
            }
          }
          const readNext = (): void => {
            if (closed) return
            input.read_bytes_async(
              16 * 1024,
              GLib.PRIORITY_DEFAULT,
              cancellable,
              (stream, readResult) => {
                if (closed) return
                try {
                  const bytes = stream?.read_bytes_finish(readResult)
                  if (!bytes || bytes.get_size() === 0) {
                    close()
                    handlers.onClose()
                    return
                  }
                  const data = bytes.get_data()
                  if (!data) {
                    close()
                    handlers.onError()
                    return
                  }
                  handlers.onData(decoder.push(data))
                  readNext()
                } catch {
                  // A read we cancelled ourselves is an orderly end, not a
                  // socket failure; reporting it as an error once made every
                  // local shutdown degrade the monitor and burn a reconnect.
                  const cancelled = cancellable.is_cancelled()
                  close()
                  if (cancelled) {
                    handlers.onClose()
                  } else {
                    handlers.onError()
                  }
                }
              },
            )
          }
          readNext()
          resolve({ close })
        } catch (error) {
          this.pending.delete(cancellable)
          reject(error)
        }
      })
    })
  }
}

import type { SettingChangeOutcome } from "../ConfigurationStore.ts"

/**
 * What to tell a reader about a change that did not save.
 *
 * Null means there is nothing to say. A control that silently springs back is
 * the failure this reports around: the value on screen must always be the value
 * in the file, so a refused write reverts the control and says why.
 */
export function failureText(outcome: SettingChangeOutcome): string | null {
  switch (outcome.kind) {
    case "rejected":
      return outcome.messages.length > 0
        ? `Not saved — the shell would reject this configuration. ${outcome.messages[0]}`
        : "Not saved — the shell would reject this configuration."
    case "stale":
      return "Not saved — the configuration file changed outside Settings. The current value is shown."
    case "failed":
      return `Not saved — ${outcome.message}`
    case "saved":
      if (outcome.reload.kind === "shell-not-running") {
        return "Saved. No shell is running, so nothing changed on screen."
      }
      if (outcome.reload.kind === "failed") {
        return `Saved, but the shell did not reload — ${outcome.reload.reason}`
      }
      return outcome.versionUpgraded
        ? "Saved. The configuration file was upgraded to version 2."
        : null
    default:
      return null
  }
}

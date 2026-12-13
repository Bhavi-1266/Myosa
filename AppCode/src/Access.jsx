import React, { useState } from "react";
import { signInWithEmailAndPassword } from "@firebase/auth";
import { auth } from "./database";

export default function Access() {
  const [busy, setBusy] = useState(false);
  const [error, setError] = useState("");
  async function submit(event) {
    event.preventDefault();
    const fields = new FormData(event.currentTarget);
    setBusy(true);
    setError("");
    try {
      await signInWithEmailAndPassword(
        auth,
        fields.get("email"),
        fields.get("password"),
      );
    } catch (e) {
      setError(
        e.code === "auth/network-request-failed"
          ? "Firebase is unreachable. Check your connection and try again."
          : "Sign-in failed. Check your monitoring account and try again.",
      );
    } finally {
      setBusy(false);
    }
  }
  return (
    <form className="panel pad access" onSubmit={submit}>
      <h2>Sign in to view recordings</h2>
      <p>Use a monitoring account for this Firebase project.</p>
      <label>
        Email
        <input name="email" type="email" autoComplete="username" required />
      </label>
      <label>
        Password
        <input
          name="password"
          type="password"
          autoComplete="current-password"
          required
        />
      </label>
      <button disabled={busy}>{busy ? "Signing in…" : "Sign in"}</button>
      {error && <p role="alert">{error}</p>}
    </form>
  );
}

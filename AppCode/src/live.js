import { useEffect, useState } from "react";
import { onValue, ref, set } from "@firebase/database";
import { auth, database, sessionIndex } from "./database";

export function useIndex(enabled) {
  const [state, update] = useState({ ids: [], error: "", loaded: false });
  useEffect(() => {
    if (!enabled) return;
    const controller = new AbortController();
    let timer;
    async function refresh() {
      try {
        const token = await auth.currentUser.getIdToken();
        const url = new URL(sessionIndex);
        url.searchParams.set("auth", token);
        const response = await fetch(url, {
          signal: controller.signal,
          cache: "no-store",
        });
        if (!response.ok)
          throw Error(
            "Session list unavailable (HTTP " + response.status + ").",
          );
        const ids = Object.keys((await response.json()) ?? {}).sort((a, b) =>
          b.localeCompare(a, "en", { numeric: true }),
        );
        if (!controller.signal.aborted)
          update({ ids, error: "", loaded: true });
      } catch (e) {
        if (!controller.signal.aborted)
          update((prev) => ({ ...prev, error: e.message, loaded: true }));
      } finally {
        if (!controller.signal.aborted) timer = setTimeout(refresh, 30000);
      }
    }
    refresh();
    return () => {
      controller.abort();
      clearTimeout(timer);
    };
  }, [enabled]);
  return state;
}

export function useValue(path) {
  const [state, update] = useState({});
  useEffect(() => {
    if (!path) return;
    return onValue(
      ref(database, path),
      (snapshot) => update({ path, value: snapshot.val() }),
      (error) => update({ path, error: error.message }),
    );
  }, [path]);
  return state.path === path ? state : {};
}

export function writeFlag(name, value) {
  return set(ref(database, name), value);
}

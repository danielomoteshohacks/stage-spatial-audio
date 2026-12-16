// The backend URL comes from the build (VITE_BACKEND_URL) and can be overridden per browser, so the
// same deployed page can point at a laptop on the Wi-Fi or at the Space without a rebuild.

const STORAGE_KEY = "soundstage.backendUrl";

/** The public processing server. A production build uses it when VITE_BACKEND_URL is not set. */
export const PUBLIC_BACKEND = "https://danieltesh-soundstage.hf.space";
const LOCAL_BACKEND = "http://127.0.0.1:7860";
const LOCAL_HOSTS = new Set(["localhost", "127.0.0.1", "0.0.0.0", "[::1]", "::1"]);

/**
 * The backend a fresh visitor gets. The deployed site was once built without VITE_BACKEND_URL and
 * fell back to 127.0.0.1, so every visitor's browser tried to reach a server on their own machine
 * and the page failed with network errors. A production build therefore never defaults to a local
 * address: only the dev server does, where the backend really is on the same machine.
 */
export function defaultBackend(envUrl: string | undefined, production: boolean): string {
  const fromEnv = envUrl?.trim();
  if (fromEnv) return fromEnv;
  return production ? PUBLIC_BACKEND : LOCAL_BACKEND;
}

export const BUILD_DEFAULT_BACKEND = defaultBackend(
  import.meta.env?.VITE_BACKEND_URL as string | undefined,
  Boolean(import.meta.env?.PROD),
);

/**
 * A local backend saved or built into a page that is itself served from the internet can never
 * answer (127.0.0.1 is the visitor's own device), so such a page uses the public server instead.
 */
export function usableOnPage(url: string, pageHost: string | null): string {
  if (!pageHost || LOCAL_HOSTS.has(pageHost)) return url;
  try {
    if (LOCAL_HOSTS.has(new URL(url).hostname)) return PUBLIC_BACKEND;
  } catch {
    return PUBLIC_BACKEND;
  }
  return url;
}

function pageHostname(): string | null {
  try {
    return typeof location === "undefined" ? null : location.hostname;
  } catch {
    return null;
  }
}

export type KeyValueStore = Pick<Storage, "getItem" | "setItem" | "removeItem">;

function browserStorage(): KeyValueStore | null {
  // localStorage throws in some private modes and when site data is blocked.
  try {
    return typeof localStorage === "undefined" ? null : localStorage;
  } catch {
    return null;
  }
}

/** Trim, add http:// when no scheme was typed, drop trailing slashes. Throws on nonsense. */
export function normaliseBackendUrl(raw: string): string {
  let value = raw.trim();
  if (!value) throw new Error("Enter the backend address, for example http://127.0.0.1:7860");
  if (!/^[a-z][a-z0-9+.-]*:\/\//i.test(value)) value = `http://${value}`;
  let url: URL;
  try {
    url = new URL(value);
  } catch {
    throw new Error(`"${raw}" is not a web address`);
  }
  if (url.protocol !== "http:" && url.protocol !== "https:") {
    throw new Error("The backend address must start with http:// or https://");
  }
  return `${url.origin}${url.pathname}`.replace(/\/+$/, "");
}

export function loadBackendUrl(
  store: KeyValueStore | null = browserStorage(),
  pageHost: string | null = pageHostname(),
): string {
  try {
    const saved = store?.getItem(STORAGE_KEY);
    if (saved) return usableOnPage(normaliseBackendUrl(saved), pageHost);
  } catch {
    // A corrupt saved value falls back to the build default rather than breaking the page.
  }
  return usableOnPage(normaliseBackendUrl(BUILD_DEFAULT_BACKEND), pageHost);
}

export function saveBackendUrl(raw: string, store: KeyValueStore | null = browserStorage()): string {
  const url = normaliseBackendUrl(raw);
  try {
    if (url === normaliseBackendUrl(BUILD_DEFAULT_BACKEND)) store?.removeItem(STORAGE_KEY);
    else store?.setItem(STORAGE_KEY, url);
  } catch {
    // Not persisted, but still used for this visit.
  }
  return url;
}

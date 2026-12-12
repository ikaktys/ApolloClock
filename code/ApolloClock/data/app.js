const form = document.querySelector("#settingsForm");
const message = document.querySelector("#message");
const alarmMode = document.querySelector("#alarmMode");
const alarmDateField = document.querySelector("#alarmDateField");
const weekdaysField = document.querySelector("#weekdaysField");
const silenceButton = document.querySelector("#silenceButton");
const brightnessSlider = document.querySelector("#brightnessPercent");
const brightnessValue = document.querySelector("#brightnessValue");
const fadeDurationSlider = document.querySelector("#fadeDurationMs");
const fadeDurationValue = document.querySelector("#fadeDurationValue");
let formLoaded = false;
let formDirty = false;
let brightnessTimer;
let brightnessQueue = Promise.resolve();
let fadeTimer;
let fadeQueue = Promise.resolve();

function formatFadeDuration(durationMs) {
  return (durationMs / 1000).toFixed(2).replace(/\.?0+$/, "").replace(".", ",");
}

function showMessage(text, kind = "") {
  message.textContent = text;
  message.className = `message ${kind}`;
}

function updateConditionalFields() {
  alarmDateField.hidden = alarmMode.value !== "once";
  weekdaysField.hidden = alarmMode.value !== "weekdays";
}

function setForm(settings) {
  if (!settings) return;
  document.querySelector("#timezone").value = settings.timezone;
  document.querySelector("#ntpServer").value = settings.ntpServer;
  document.querySelector("#alarmEnabled").checked = settings.alarmEnabled;
  alarmMode.value = settings.alarmMode;
  document.querySelector("#alarmTime").value = settings.alarmTime;
  document.querySelector("#alarmDate").value = settings.alarmDate;
  document.querySelector("#alarmDurationSeconds").value =
    String(settings.alarmDurationSeconds);
  brightnessSlider.value = String(settings.brightnessPercent);
  brightnessValue.value = settings.brightnessPercent;
  fadeDurationSlider.value = String(settings.fadeDurationMs);
  fadeDurationValue.value = formatFadeDuration(settings.fadeDurationMs);

  document.querySelectorAll('input[name="weekday"]').forEach((input) => {
    input.checked = (settings.weekdaysMask & (1 << Number(input.value))) !== 0;
  });
  updateConditionalFields();
  formDirty = false;
}

function queueBrightnessUpdate(value, persist) {
  brightnessQueue = brightnessQueue.catch(() => {}).then(async () => {
    const response = await fetch("/api/brightness", {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify({ brightnessPercent: Number(value), persist })
    });
    const result = await response.json();
    if (!response.ok) {
      throw new Error(result.error || "Helligkeit konnte nicht übernommen werden.");
    }
    if (persist) {
      showMessage(`Helligkeit auf ${value} % gesetzt und gespeichert.`, "success");
    }
  }).catch((error) => {
    showMessage(error.message, "error");
  });
  return brightnessQueue;
}

function queueFadeUpdate(durationMs, persist) {
  fadeQueue = fadeQueue.catch(() => {}).then(async () => {
    const response = await fetch("/api/fade", {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify({
        fadeDurationMs: Number(durationMs),
        persist
      })
    });
    const result = await response.json();
    if (!response.ok) {
      throw new Error(result.error || "Fade-Einstellung konnte nicht übernommen werden.");
    }
    if (persist) {
      showMessage(Number(durationMs) === 0
        ? "Ziffern-Fade ausgeschaltet und gespeichert."
        : `Fade-Dauer auf ${formatFadeDuration(Number(durationMs))} s je Phase gesetzt und gespeichert.`,
      "success");
    }
  }).catch((error) => {
    showMessage(error.message, "error");
  });
  return fadeQueue;
}

async function refreshStatus() {
  try {
    const response = await fetch("/api/status", { cache: "no-store" });
    if (!response.ok) throw new Error(`Statusabfrage fehlgeschlagen (${response.status}).`);
    const status = await response.json();
    document.querySelector("#clockTime").textContent = status.time;
    document.querySelector("#clockDate").textContent = status.date;

    const badge = document.querySelector("#connectionBadge");
    badge.textContent = status.wifiConnected
      ? `WLAN · ${status.ip}`
      : "WLAN nicht verbunden";
    badge.classList.toggle("online", status.wifiConnected);

    const states = [
      status.rtcAvailable ? "DS3231 bereit" : "DS3231 nicht gefunden",
      status.ntpReady ? "NTP synchronisiert" : "NTP wartet",
      status.alarmRinging
        ? "Wecker klingelt"
        : status.settings.alarmEnabled
          ? "Wecker aktiv"
          : "Wecker aus"
    ];
    document.querySelector("#deviceInfo").textContent = states.join(" · ");
    silenceButton.hidden = !status.alarmRinging;

    if (!formLoaded || !formDirty) {
      setForm(status.settings);
      formLoaded = true;
    }
    if (status.clockValid) {
      document.querySelector("#alarmDate").min = status.date;
    }
  } catch (error) {
    document.querySelector("#connectionBadge").textContent = "Gerät nicht erreichbar";
    document.querySelector("#connectionBadge").classList.remove("online");
    showMessage(error.message, "error");
  }
}

alarmMode.addEventListener("change", updateConditionalFields);

form.addEventListener("submit", async (event) => {
  event.preventDefault();
  const button = form.querySelector('button[type="submit"]');
  button.disabled = true;
  showMessage("Einstellungen werden gespeichert …");

  const weekdays = Array.from(
    document.querySelectorAll('input[name="weekday"]:checked')
  ).map((input) => Number(input.value));
  const settings = {
    timezone: document.querySelector("#timezone").value,
    ntpServer: document.querySelector("#ntpServer").value.trim(),
    alarmEnabled: document.querySelector("#alarmEnabled").checked,
    alarmMode: alarmMode.value,
    alarmTime: document.querySelector("#alarmTime").value,
    alarmDate: document.querySelector("#alarmDate").value,
    weekdays,
    alarmDurationSeconds: Number(
      document.querySelector("#alarmDurationSeconds").value
    ),
    brightnessPercent: Number(brightnessSlider.value),
    fadeDurationMs: Number(fadeDurationSlider.value)
  };

  try {
    const response = await fetch("/api/settings", {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify(settings)
    });
    const result = await response.json();
    if (!response.ok) throw new Error(result.error || "Speichern fehlgeschlagen.");
    showMessage("Einstellungen gespeichert.", "success");
    formDirty = false;
    await refreshStatus();
  } catch (error) {
    showMessage(error.message, "error");
  } finally {
    button.disabled = false;
  }
});

form.addEventListener("input", () => {
  formDirty = true;
});
form.addEventListener("change", () => {
  formDirty = true;
});
brightnessSlider.addEventListener("input", () => {
  brightnessValue.value = brightnessSlider.value;
  window.clearTimeout(brightnessTimer);
  const value = brightnessSlider.value;
  brightnessTimer = window.setTimeout(() => {
    queueBrightnessUpdate(value, false);
  }, 80);
});
brightnessSlider.addEventListener("change", () => {
  window.clearTimeout(brightnessTimer);
  queueBrightnessUpdate(brightnessSlider.value, true);
});
fadeDurationSlider.addEventListener("input", () => {
  fadeDurationValue.value = formatFadeDuration(Number(fadeDurationSlider.value));
  window.clearTimeout(fadeTimer);
  const durationMs = fadeDurationSlider.value;
  fadeTimer = window.setTimeout(() => {
    queueFadeUpdate(durationMs, false);
  }, 80);
});
fadeDurationSlider.addEventListener("change", () => {
  window.clearTimeout(fadeTimer);
  queueFadeUpdate(fadeDurationSlider.value, true);
});

silenceButton.addEventListener("click", async () => {
  silenceButton.disabled = true;
  try {
    const response = await fetch("/api/silence", { method: "POST" });
    if (!response.ok) throw new Error("Wecker konnte nicht stummgeschaltet werden.");
    showMessage("Wecker stummgeschaltet.", "success");
    await refreshStatus();
  } catch (error) {
    showMessage(error.message, "error");
  } finally {
    silenceButton.disabled = false;
  }
});

updateConditionalFields();
refreshStatus();
window.setInterval(refreshStatus, 5000);

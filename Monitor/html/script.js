"use strict";

// Looks up an interface element by its HTML ID.
const byId = (id) => document.getElementById(id);
// Formats decimals for display using a comma separator.
const formatDecimal = (value) => String(value).replace(".", ",");

const connectForm = byId("connectForm"); // Manual master connection form.
const portInput = byId("portNameInput"); // Serial port path entered by the operator.
const connectButton = byId("sendPortNameBtn"); // Starts registration on the selected port.
const findMasterButton = byId("findMasterButton"); // Starts or cancels an automatic port search.
const connectionStatus = byId("connectionStatus"); // Shows the master connection phase.
const connectionError = byId("connectionError"); // Shows the latest connection error.

const pumpRows = byId("pumpRows"); // Pump list in the manual control tab.
const pumpListEmpty = byId("pumpListEmpty"); // Message shown while the manual pump list is empty.
const selectedPump = byId("selectedPump"); // Details and controls for the selected pump.
const selectedTitle = byId("selectedPumpTitle"); // Name and ID of the pump selected for manual control.
const selectedStatus = byId("selectedPumpStatus"); // Connection and limit status of the selected pump.
const emptySelection = byId("emptySelection"); // Message shown before a pump is selected for manual control.
const rotateForm = byId("rotateForm"); // Submits a manual rotation request.
const rotationFields = byId("rotationFields"); // Disables rotation controls together when dispatch is unavailable.
const rotationUnit = byId("rotationUnit"); // Chooses motor turns or a volume in microliters.
const turnsInput = byId("turnsInput"); // Requested number of whole motor turns.
const volumeInput = byId("volumeInput"); // Requested volume in microliters.
const volumeHint = byId("volumeHint"); // Shows the current volume per turn or how to set it.
const rotateButton = byId("rotateButton"); // Submits the requested rotation.
const directionSelect = byId("directionSelect"); // Chooses the motor direction allowed by the active limits.
const rotationFeedback = byId("rotationFeedback"); // Reports rotation dispatch status or validation errors.

const settingsRows = byId("settingsPumpRows"); // Pump list in the settings tab.
const settingsForm = byId("pumpSettingsForm"); // Edits the selected pump settings.
const settingsFields = byId("pumpSettingsFields"); // Disables settings fields while an action is pending.
const pumpIdInput = byId("pumpIdInput"); // Address to add to the list of configured pumps.
const pumpNameInput = byId("pumpNameInput"); // Editable display name for the selected pump.
const pumpVolumeInput = byId("pumpVolumeInput"); // Editable calibration value in microliters per motor turn.
const applySettingsButton = byId("applyPumpSettings"); // Applies edits to the selected pump.
const resetSettingsButton = byId("resetPumpSettings"); // Discards the selected pump settings draft.
const loadConfigurationButton = byId("loadConfigurationButton"); // Opens the configuration file picker.
const saveConfigurationButton = byId("saveConfigurationButton"); // Exports persistent pump settings.
const configurationFile = byId("configurationFile"); // Hidden file input used to import a JSON configuration.
const settingsFeedback = byId("settingsFeedback"); // Reports the outcome of an operation in the settings tab.

const openCalibrationButton = byId("openCalibration"); // Opens or resumes calibration for the selected pump.
const calibrationDialog = byId("calibrationDialog"); // Modal dialog for running a trial and applying a measurement.
const calibrationStartForm = byId("calibrationStartForm"); // Submits the requested trial volume.
const calibrationMeasureForm = byId("calibrationMeasureForm"); // Submits the observed volume after the trial.
const calibrationTarget = byId("calibrationTarget"); // Desired trial volume in microliters.
const calibrationMeasured = byId("calibrationMeasured"); // Actual dispensed volume in microliters.
const startCalibrationButton = byId("startCalibrationTrial"); // Dispatches the trial rotation.
const applyCalibrationButton = byId("applyCalibrationTrial"); // Applies the value calculated from the measurement.
const resetCalibrationButton = byId("resetCalibrationTrial"); // Discards the current calibration trial.
const calibrationFeedback = byId("calibrationFeedback"); // Shows errors for actions in the calibration dialog.

// Maps status values from the native snapshot to their display labels.
const statusLabels = {
    offline: "Нет связи",
    online: "На связи",
    forwardLocked: "Концевик спереди",
    reverseLocked: "Концевик сзади",
};

// Indexes rendered manual-control rows by pump ID.
const rows = new Map();
// Indexes rendered settings rows by pump ID.
const settingsRowItems = new Map();
// Keeps unapplied settings by pump ID across selection and refreshes.
const settingsDrafts = new Map();
// Latest Monitor snapshot. Undefined until the first native update.
let state;
// Pump selected for manual control, or null.
let selectedId = null;
// Pump selected in the settings tab, or null.
let settingsId = null;
// Kind of native connection action in progress, or null.
let connectionRequest = null;
// Tracks the pending JavaScript rotation request to the native bridge.
let submittingRotation = false;
// Prevents concurrent settings actions while a native reply is pending.
let settingsBusy = false;
// Prevents overlapping requests from the calibration dialog.
let calibrationBusy = false;
// Pump targeted by the calibration dialog, or null before it first opens.
let calibrationPumpId = null;

// Tab buttons in DOM order for keyboard navigation.
const tabs = Array.from(document.querySelectorAll('[role="tab"]'));

// Selects a tab and updates keyboard focus order and panel visibility.
function activateTab(tab) {
    for (const item of tabs) {
        const active = item === tab;
        item.setAttribute("aria-selected", String(active));
        item.tabIndex = active ? 0 : -1;
        byId(item.getAttribute("aria-controls")).hidden = !active;
    }
}

// Registers mouse selection and arrow, Home, and End navigation for the tabs.
tabs.forEach((tab, index) => {
    tab.addEventListener("click", () => activateTab(tab));
    tab.addEventListener("keydown", (event) => {
        const matchingTab = {
            ArrowLeft: tabs[(index + tabs.length - 1) % tabs.length],
            ArrowRight: tabs[(index + 1) % tabs.length],
            Home: tabs[0],
            End: tabs[tabs.length - 1],
        }[event.key];
        if (matchingTab) {
            event.preventDefault();
            activateTab(matchingTab);
            matchingTab.focus();
        }
    });
});

// Displays the connection error and hides the message when it is empty.
function showConnectionError(message) {
    connectionError.textContent = message;
    connectionError.hidden = !message;
}

// Updates rotation feedback and applies its error style when needed.
function showRotationFeedback(message, error = false) {
    rotationFeedback.textContent = message;
    rotationFeedback.classList.toggle("error", error);
}

// Parses a positive finite decimal with either separator. Returns NaN on invalid input.
function parsePositiveDecimal(text) {
    const normalized = text.trim().replace(",", ".");
    const value = Number(normalized);
    const decimal = /^(?:\d+(?:\.\d*)?|\.\d+)(?:e[+-]?\d+)?$/i;
    return decimal.test(normalized) && Number.isFinite(value) && value > 0 ? value : NaN;
}

// Sets connection controls from the current snapshot and any pending native action.
function updateConnectControls() {
    const connection = state?.connection;
    const searching = connection === "searching";
    const cancelling = connectionRequest === "cancel" || connection === "cancellingSearch";
    portInput.disabled = connectButton.disabled = Boolean(connectionRequest) || connection !== "disconnected";
    findMasterButton.disabled = Boolean(connectionRequest) || (connection !== "disconnected" && !searching);
    connectButton.textContent = connectionRequest === "connect" || connection === "connecting"
        ? "Подключение…"
        : "Подключить";
    findMasterButton.textContent = cancelling ? "Отмена…" : searching ? "Отменить поиск" : "Найти Master";
}

// Formats a pump ID with its display name when one is set.
function pumpLabel(pump) {
    return pump.name ? `${pump.name} · №${pump.id}` : `Насос ${pump.id}`;
}

// Sets the human-readable status and the value used by CSS.
function renderStatus(element, status) {
    element.textContent = statusLabels[status];
    element.dataset.status = status;
}

// Updates existing pump rows and inserts newly discovered pumps in ID order.
function updatePumpRows(pumps, list, items, select) {
    for (const pump of pumps) {
        let row = items.get(pump.id);
        if (!row) {
            const item = document.createElement("li");
            const button = document.createElement("button");
            button.type = "button";
            button.className = "pump-row";
            const name = document.createElement("strong");
            const status = document.createElement("span");
            status.className = "status";
            button.append(name, status);
            button.addEventListener("click", () => select(pump.id));
            item.append(button);
            const nextPump = pumps.find((other) => other.id > pump.id && items.has(other.id));
            list.insertBefore(item, nextPump ? items.get(nextPump.id).item : null);
            row = { item, button, name, status };
            items.set(pump.id, row);
        }
        row.name.textContent = pumpLabel(pump);
        renderStatus(row.status, pump.status);
    }
}

// Selects a pump for manual control and clears the previous feedback.
function selectManualPump(id) {
    selectedId = id;
    showRotationFeedback("");
    renderSelection();
}

// Renders the selected pump and applies rotation constraints from its state.
function renderSelection() {
    const pump = state?.pumps.find((item) => item.id === selectedId);
    selectedPump.hidden = !pump;
    emptySelection.hidden = Boolean(pump);
    for (const [id, row] of rows) {
        row.button.setAttribute("aria-pressed", String(id === selectedId));
    }
    if (!pump) {
        return;
    }

    selectedTitle.textContent = pumpLabel(pump);
    renderStatus(selectedStatus, pump.status);
    const calibrating = state.calibration?.pumpId === pump.id && !state.calibration.error;
    rotationFields.disabled = pump.status === "offline" || submittingRotation || Boolean(state.rotation?.pending)
        || calibrating;

    const byVolume = rotationUnit.value === "volume";
    const volumePerTurn = pump.volumePerTurnMicroliters;
    byId("rotationTurns").hidden = turnsInput.disabled = byVolume;
    byId("rotationVolume").hidden = !byVolume;
    volumeInput.disabled = !byVolume || !volumePerTurn;
    rotateButton.disabled = byVolume && !volumePerTurn;
    volumeHint.textContent = volumePerTurn
        ? `${formatDecimal(volumePerTurn)} мкл за оборот`
        : "Задайте «Объём за 1 оборот» во вкладке «Настройки насосов».";

    const forward = directionSelect.options[0];
    const reverse = directionSelect.options[1];
    forward.disabled = pump.status === "forwardLocked";
    reverse.disabled = pump.status === "reverseLocked";
    if (forward.selected && forward.disabled) {
        directionSelect.value = "reverse";
    }
    if (reverse.selected && reverse.disabled) {
        directionSelect.value = "forward";
    }

    if (calibrating) {
        showRotationFeedback("Завершите или сбросьте калибровку во вкладке «Настройки насосов».");
    } else if (state.rotation?.pumpId === pump.id) {
        showRotationFeedback(state.rotation.message, state.rotation.error);
    }
}

// Applies a native Monitor snapshot to the connection controls and both pump tabs.
window.renderMonitor = function (snapshot) {
    if (!state) {
        turnsInput.max = snapshot.maxTurns;
        byId("turnsHint").textContent = `От 1 до ${snapshot.maxTurns} целых оборотов`;
        pumpIdInput.min = snapshot.minPumpId;
        pumpIdInput.max = snapshot.maxPumpId;
    }
    if (!state || snapshot.port !== state.port
        || (snapshot.connection === "connected" && state.connection !== "connected")) {
        portInput.value = snapshot.port;
    }

    if ((state?.connection === "connected" && snapshot.connection === "disconnected")
        || (state?.calibration?.pumpId === selectedId && !state.calibration.error
            && (snapshot.calibration?.pumpId !== selectedId || snapshot.calibration.error))) {
        showRotationFeedback("");
    }
    state = snapshot;
    updateConnectControls();
    connectionStatus.textContent = {
        disconnected: state.connectionLost ? "Связь с Master потеряна" : "Master не подключён",
        connecting: "Ожидание ответа Master",
        searching: state.searchPort ? `Поиск Master… ${state.searchPort}` : "Поиск Master…",
        cancellingSearch: "Отмена поиска Master…",
        connected: "Master подключён",
    }[state.connection];
    connectionStatus.dataset.status = state.connectionLost ? "lost" : state.connection;
    showConnectionError(state.connectionError);

    updatePumpRows(state.pumps, pumpRows, rows, selectManualPump);
    pumpListEmpty.hidden = state.pumps.length > 0;
    pumpListEmpty.textContent = state.connection === "connected"
        ? "Ожидание данных о насосах."
        : "Подключите Master или добавьте насос в настройках.";
    renderSelection();

    updatePumpRows(state.pumps, settingsRows, settingsRowItems, selectSettingsPump);
    byId("settingsListEmpty").hidden = state.pumps.length > 0;
    settingsId ??= state.pumps[0]?.id ?? null;
    renderSettings();
};

// Updates the settings message and applies its error style when needed.
function showSettingsFeedback(message, error = false) {
    settingsFeedback.textContent = message;
    settingsFeedback.classList.toggle("error", error);
}

// Selects a pump for settings and clears the previous feedback.
function selectSettingsPump(id) {
    settingsId = id;
    showSettingsFeedback("");
    renderSettings();
}

// Converts persisted settings to strings suitable for the edit fields.
function settingsInputValues(pump) {
    return { name: pump.name, volume: pump.volumePerTurnMicroliters?.toString() ?? "" };
}

// Returns why a pump cannot start a calibration trial, or an empty string.
function calibrationUnavailable(pump) {
    if (state.calibration) {
        return `Завершите или сбросьте калибровку насоса №${state.calibration.pumpId}.`;
    }
    if (state.connection !== "connected" || pump.status === "offline") {
        return "Калибровка доступна, когда насос на связи.";
    }
    if (pump.status === "forwardLocked") {
        return "Пробную подачу блокирует передний концевик.";
    }
    if (!pump.volumePerTurnMicroliters) {
        return "Сначала задайте и примените объём за оборот.";
    }
    if (settingsDrafts.has(pump.id)) {
        return "Сначала примените или отмените правки.";
    }
    if (state.rotation?.pending) {
        return "Дождитесь отправки предыдущей команды.";
    }
    return "";
}

// Renders the selected settings, pending edits, and calibration availability.
function renderSettings() {
    const disabled = !state || settingsBusy;
    for (const control of [pumpIdInput, byId("addPumpButton"), settingsFields,
                            loadConfigurationButton, saveConfigurationButton]) {
        control.disabled = disabled;
    }

    const pump = state?.pumps.find((item) => item.id === settingsId);
    settingsForm.hidden = !pump;
    byId("emptySettings").hidden = Boolean(pump);
    for (const [id, row] of settingsRowItems) {
        row.button.setAttribute("aria-pressed", String(id === settingsId));
    }
    if (!pump) {
        return;
    }

    byId("settingsPumpTitle").textContent = pumpLabel(pump);
    renderStatus(byId("settingsPumpStatus"), pump.status);
    const draft = settingsDrafts.get(pump.id);
    const { name, volume } = draft ?? settingsInputValues(pump);
    const trial = state.calibration?.pumpId === pump.id ? state.calibration : null;
    const calibrating = Boolean(trial && !trial.error);
    pumpNameInput.disabled = pumpVolumeInput.disabled = calibrating;
    if (pumpNameInput.value !== name) {
        pumpNameInput.value = name;
    }
    if (pumpVolumeInput.value !== volume) {
        pumpVolumeInput.value = volume;
    }
    applySettingsButton.disabled = !draft || calibrating;
    resetSettingsButton.hidden = !draft;

    const unavailable = trial ? "" : calibrationUnavailable(pump);
    openCalibrationButton.disabled = calibrationBusy || Boolean(unavailable);
    openCalibrationButton.textContent = trial ? "Продолжить калибровку" : "Калибровать…";
    byId("calibrationHint").textContent = unavailable;
    renderCalibration();
}

// Updates the open dialog with a trial preview, dispatch result, or measurement controls.
function renderCalibration() {
    if (!calibrationDialog.open) {
        return;
    }
    const pump = state.pumps.find((item) => item.id === calibrationPumpId);
    const trial = state.calibration?.pumpId === pump.id ? state.calibration : null;
    byId("calibrationPump").textContent = pumpLabel(pump);
    calibrationStartForm.hidden = Boolean(trial);
    byId("calibrationTrial").hidden = !trial;

    if (trial) {
        const canMeasure = !trial.pending && !trial.error;
        byId("calibrationDispense").textContent =
            `Пробный объём ${formatDecimal(trial.targetVolume)} мкл · ${formatDecimal(trial.turns)} об.`;
        const status = byId("calibrationStatus");
        status.textContent = trial.error || (trial.pending
            ? "Отправка команды…"
            : "Команда отправлена. Дождитесь остановки насоса и измерьте вышедший объём.");
        status.classList.toggle("error", Boolean(trial.error));
        calibrationMeasureForm.hidden = !canMeasure;
        calibrationMeasured.disabled = calibrationBusy;
        resetCalibrationButton.disabled = calibrationBusy || trial.pending;

        const corrected = parsePositiveDecimal(calibrationMeasured.value) / trial.turns;
        const valid = Number.isFinite(corrected) && corrected > 0;
        applyCalibrationButton.disabled = calibrationBusy || !canMeasure || !valid;
        byId("calibrationComparison").textContent = valid
            ? `${formatDecimal(trial.initialVolumePerTurn)} → ${formatDecimal(corrected)} мкл за оборот`
            : "Введите измеренный объём больше нуля.";
        return;
    }

    const current = pump.volumePerTurnMicroliters;
    byId("calibrationCurrent").textContent = current ? `Сейчас ${formatDecimal(current)} мкл за оборот.` : "";
    const amount = parsePositiveDecimal(calibrationTarget.value);
    const steps = Math.round(amount / current * state.microstepsPerTurn);
    const valid = steps >= 1 && steps <= state.maxTurns * state.microstepsPerTurn;
    const limit = `Максимум ${state.maxTurns} оборотов за пробу.`;
    const unavailable = calibrationUnavailable(pump);
    let preview = limit;
    if (valid) {
        preview = `${formatDecimal(steps / state.microstepsPerTurn)} об. · ${limit}`;
    } else if (steps === 0) {
        preview = `Объём слишком мал для одного микрошага. ${limit}`;
    } else if (steps > 0) {
        preview = `Для этого объёма нужно больше ${state.maxTurns} оборотов.`;
    } else if (calibrationTarget.value.trim()) {
        preview = `Введите объём больше нуля. ${limit}`;
    }
    byId("calibrationTurns").textContent = unavailable || preview;
    calibrationTarget.disabled = calibrationBusy;
    startCalibrationButton.disabled = calibrationBusy || Boolean(unavailable) || !valid;
}

// Opens the dialog on the selected pump and preserves inputs when resuming a trial.
openCalibrationButton.addEventListener("click", () => {
    if (openCalibrationButton.disabled) {
        return;
    }
    calibrationPumpId = settingsId;
    const trial = state.calibration;
    if (!trial) {
        calibrationTarget.value = "";
        calibrationMeasured.value = "";
        calibrationFeedback.textContent = "";
    }
    calibrationDialog.showModal();
    renderCalibration();
    if (!trial) {
        calibrationTarget.focus();
    } else if (!trial.pending && !trial.error) {
        calibrationMeasured.focus();
    }
});

// Closes the modal while keeping the native trial available.
byId("closeCalibration").addEventListener("click", () => calibrationDialog.close());

// Recomputes the preview whenever the operator edits either calibration volume.
for (const input of [calibrationTarget, calibrationMeasured]) {
    input.addEventListener("input", () => {
        calibrationFeedback.textContent = "";
        renderCalibration();
    });
}

// Runs one native calibration action and reports its result before re-enabling the controls.
async function runCalibrationAction(action, successMessage) {
    calibrationBusy = true;
    calibrationFeedback.textContent = "";
    renderSettings();
    try {
        const { error } = await action();
        if (error) {
            calibrationFeedback.textContent = error;
        } else if (successMessage) {
            calibrationDialog.close();
            showSettingsFeedback(successMessage);
        }
    } catch {
        calibrationFeedback.textContent = "Не удалось выполнить операцию калибровки.";
    } finally {
        calibrationBusy = false;
        renderSettings();
    }
}

// Requests a calibration trial when the current form allows submission.
calibrationStartForm.addEventListener("submit", (event) => {
    event.preventDefault();
    if (!startCalibrationButton.disabled) {
        const volume = parsePositiveDecimal(calibrationTarget.value);
        runCalibrationAction(() => window.startCalibration(calibrationPumpId, volume));
    }
});

// Sends the measured volume and closes the dialog after it is applied.
calibrationMeasureForm.addEventListener("submit", (event) => {
    event.preventDefault();
    if (!applyCalibrationButton.disabled) {
        const volume = parsePositiveDecimal(calibrationMeasured.value);
        runCalibrationAction(() => window.applyCalibration(calibrationPumpId, volume),
            `Калибровка насоса №${calibrationPumpId} применена.`);
    }
});

// Resets the native trial when dispatch is no longer pending.
resetCalibrationButton.addEventListener("click", () => {
    if (!resetCalibrationButton.disabled) {
        runCalibrationAction(() => window.resetCalibration(calibrationPumpId), "Замер сброшен.");
    }
});

// Serializes settings actions and applies the success callback after a successful native reply.
async function runSettingsAction(action, successMessage, onSuccess) {
    if (!state || settingsBusy) {
        return;
    }
    settingsBusy = true;
    showSettingsFeedback("");
    renderSettings();
    try {
        const result = await action();
        if (result.error) {
            showSettingsFeedback(result.error, true);
        } else if (!result.cancelled) {
            onSuccess?.(result);
            showSettingsFeedback(successMessage);
        }
    } catch {
        showSettingsFeedback("Не удалось выполнить операцию с настройками насосов.", true);
    } finally {
        settingsBusy = false;
        renderSettings();
    }
}

// Adds a pump by ID and selects it for editing.
byId("addPumpForm").addEventListener("submit", async (event) => {
    event.preventDefault();
    const id = pumpIdInput.valueAsNumber;
    await runSettingsAction(() => window.addPump(id), `Насос №${id} добавлен.`, () => {
        settingsId = id;
        pumpIdInput.value = "";
    });
    if (!byId("settingsPanel").hidden) {
        pumpIdInput.focus();
    }
});

// Stores unsaved settings and removes the draft once the edit matches the saved values.
settingsForm.addEventListener("input", () => {
    const pump = state.pumps.find((item) => item.id === settingsId);
    const original = settingsInputValues(pump);
    const draft = { name: pumpNameInput.value, volume: pumpVolumeInput.value };
    if (draft.name === original.name && draft.volume === original.volume) {
        settingsDrafts.delete(settingsId);
    } else {
        settingsDrafts.set(settingsId, draft);
    }
    showSettingsFeedback("");
    renderSettings();
});

// Drops unapplied edits for the selected pump.
resetSettingsButton.addEventListener("click", () => {
    settingsDrafts.delete(settingsId);
    showSettingsFeedback("");
    renderSettings();
});

// Validates the volume and sends the selected pump settings to the native bridge.
settingsForm.addEventListener("submit", (event) => {
    event.preventDefault();
    const id = settingsId;
    const draft = settingsDrafts.get(id);
    if (!draft) {
        return;
    }

    const volume = draft.volume.trim() ? parsePositiveDecimal(draft.volume) : null;
    if (Number.isNaN(volume)) {
        showSettingsFeedback("Введите объём за 1 оборот больше нуля или оставьте поле пустым.", true);
        pumpVolumeInput.focus();
        return;
    }

    const settings = { id, name: draft.name.trim(), volumePerTurnMicroliters: volume };
    runSettingsAction(() => window.updatePumpSettings(settings), `Настройки насоса №${id} применены.`,
        () => settingsDrafts.delete(id));
});

// Blocks import and export while a pump has unapplied settings.
function canUseConfigurationFile() {
    if (!settingsDrafts.size) {
        return true;
    }
    selectSettingsPump(settingsDrafts.keys().next().value);
    showSettingsFeedback("Примените или отмените правки, прежде чем работать с JSON.", true);
    return false;
}

// Opens the JSON picker once pending edits have been resolved.
loadConfigurationButton.addEventListener("click", () => {
    if (canUseConfigurationFile()) {
        configurationFile.click();
    }
});

// Reads the selected JSON file and sends its contents to the native importer.
configurationFile.addEventListener("change", () => {
    const file = configurationFile.files[0];
    configurationFile.value = "";
    if (file && canUseConfigurationFile()) {
        runSettingsAction(async () => window.loadPumpConfiguration(await file.text()), "Конфигурация загружена.");
    }
});

// Uses native export or downloads the configuration when it is returned to the page.
saveConfigurationButton.addEventListener("click", () => {
    if (canUseConfigurationFile()) {
        runSettingsAction(() => window.savePumpConfiguration(), "Конфигурация сохранена.", ({ configuration }) => {
            if (configuration) {
                const blob = new Blob([JSON.stringify(configuration, null, 2) + "\n"], { type: "application/json" });
                const link = document.createElement("a");
                link.href = URL.createObjectURL(blob);
                link.download = "pumps.json";
                link.click();
                setTimeout(() => URL.revokeObjectURL(link.href), 1000);
            }
        });
    }
});

// Runs a native connection action and clears the busy state after its reply.
async function requestConnection(kind, action, failureMessage) {
    connectionRequest = kind;
    updateConnectControls();
    showConnectionError("");
    try {
        const result = await action();
        if (result.error) {
            showConnectionError(result.error);
        }
    } catch {
        showConnectionError(failureMessage);
    } finally {
        connectionRequest = null;
        updateConnectControls();
    }
}

// Requests registration on the port entered by the operator.
connectForm.addEventListener("submit", (event) => {
    event.preventDefault();
    if (!connectButton.disabled) {
        const port = portInput.value.trim();
        requestConnection("connect", () => window.connectMaster(port), "Не удалось отправить запрос на подключение.");
    }
});

// Starts a port search or cancels the active one.
findMasterButton.addEventListener("click", () => {
    if (findMasterButton.disabled) {
        return;
    }
    if (state.connection === "searching") {
        requestConnection("cancel", () => window.cancelMasterSearch(), "Не удалось отменить поиск Master.");
    } else {
        requestConnection("search", () => window.findMaster(), "Не удалось запустить поиск Master.");
    }
});

// Updates visible fields and restrictions after a rotation unit change.
rotationUnit.addEventListener("change", renderSelection);

// Submits a manual rotation and shows failures only if the same pump is still selected.
rotateForm.addEventListener("submit", async (event) => {
    event.preventDefault();
    if (rotationFields.disabled || rotateButton.disabled || selectedId === null) {
        return;
    }
    const id = selectedId;
    const request = { id, direction: directionSelect.value };
    if (rotationUnit.value === "volume") {
        const volume = parsePositiveDecimal(volumeInput.value);
        if (Number.isNaN(volume)) {
            showRotationFeedback("Введите объём подачи больше нуля.", true);
            volumeInput.focus();
            return;
        }
        request.volumeMicroliters = volume;
    } else {
        request.turns = turnsInput.valueAsNumber;
    }
    submittingRotation = true;
    renderSelection();
    let error = "";
    try {
        const result = await window.rotatePump(request);
        error = result.error;
    } catch {
        error = "Не удалось отправить запрос на вращение.";
    } finally {
        submittingRotation = false;
        renderSelection();
        if (error && selectedId === id) {
            showRotationFeedback(error, true);
        }
    }
});

// Loads the initial native snapshot after the interface handlers are ready.
(async () => {
    try {
        window.renderMonitor(await window.getMonitorState());
    } catch {
        showConnectionError("Не удалось загрузить состояние Monitor.");
    }
})();

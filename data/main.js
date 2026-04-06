var gateway = `ws://${window.location.hostname}/ws`;
var webSocket;
var currentManualMode = false;
var powerEnabled = true;
var relayTempState = false;
var relayHumiState = false;
var relayPumpState = false;
var lastUpdate = "--";
var thresholds = { 1: 0, 2: 0, 3: 0 };
var thresholdRanges = {
    1: { min: 0, max: 100 },      // Temperature
    2: { min: 0, max: 100 },      // Humidity
    3: { min: 0, max: 100 }       // Soil Moisture
};
var automationConfig = {};
var selectedConfigDevice = "fan";
var configDevices = [
    { key: "fan", label: "FAN" },
    { key: "pump", label: "PUMP" },
    { key: "buzzer", label: "BUZZER" },
    { key: "servo", label: "SERVO" }
];
var configFields = [
    { device: "fan", key: "fan_temp_en", label: "FAN_T_EN", min: 0, max: 1, isBool: true },
    { device: "fan", key: "fan_temp_on", label: "FAN_T_ON", min: 0, max: 80, isBool: false },
    { device: "fan", key: "fan_temp_off", label: "FAN_T_OFF", min: 0, max: 80, isBool: false },
    { device: "fan", key: "fan_humi_en", label: "FAN_H_EN", min: 0, max: 1, isBool: true },
    { device: "fan", key: "fan_humi_on", label: "FAN_H_ON", min: 0, max: 100, isBool: false },
    { device: "fan", key: "fan_humi_off", label: "FAN_H_OFF", min: 0, max: 100, isBool: false },
    { device: "fan", key: "fan_soil_en", label: "FAN_SOIL_EN", min: 0, max: 1, isBool: true },
    { device: "fan", key: "fan_soil_on", label: "FAN_SOIL_ON", min: 0, max: 100, isBool: false },
    { device: "fan", key: "fan_soil_off", label: "FAN_SOIL_OFF", min: 0, max: 100, isBool: false },
    { device: "fan", key: "fan_rain_on", label: "FAN_RAIN_ON", min: 0, max: 1, isBool: true },
    { device: "pump", key: "pump_soil_en", label: "PUMP_SOIL_EN", min: 0, max: 1, isBool: true },
    { device: "pump", key: "pump_soil_on", label: "PUMP_SOIL_ON", min: 0, max: 100, isBool: false },
    { device: "pump", key: "pump_soil_off", label: "PUMP_SOIL_OFF", min: 0, max: 100, isBool: false },
    { device: "pump", key: "pump_rain_off", label: "PUMP_RAIN_OFF", min: 0, max: 1, isBool: true },
    { device: "buzzer", key: "buzzer_rain", label: "BUZZER_RAIN", min: 0, max: 1, isBool: true },
    { device: "servo", key: "servo_rain", label: "SERVO_RAIN", min: 0, max: 1, isBool: true },
    { device: "servo", key: "servo_open", label: "SERVO_OPEN", min: 0, max: 180, isBool: false },
    { device: "servo", key: "servo_close", label: "SERVO_CLOSE", min: 0, max: 180, isBool: false }
];

function normalizeThresholdValue(sensorNumber, value) {
    return Math.round(value);
}

function formatThresholdValue(sensorNumber, rawValue) {
    var numeric = parseFloat(rawValue);
    if (isNaN(numeric)) {
        return rawValue;
    }
    return numeric.toFixed(0);
}

window.addEventListener('load' , onload);

function onload() {
    initWebSocket();
    updateStatusChips();
    initTheme();
}

function setWsStatus(state) {
    var chip = document.getElementById("wsChip");
    if (!chip) return;
    if (state === "connected") {
        chip.textContent = "WebSocket: Đã kết nối";
        chip.className = "status-chip ok";
    } else if (state === "closed") {
        chip.textContent = "WebSocket: Mất kết nối (đang thử lại)";
        chip.className = "status-chip off";
    } else {
        chip.textContent = "WebSocket: Đang kết nối...";
        chip.className = "status-chip warn";
    }
}

function updateLastUpdate() {
    lastUpdate = new Date().toLocaleTimeString();
    var chip = document.getElementById("updateChip");
    if (chip) {
        chip.textContent = "Cập nhật: " + lastUpdate;
    }
}

function setChip(id, text, style) {
    var chip = document.getElementById(id);
    if (!chip) return;
    chip.textContent = text;
    chip.className = "status-chip" + (style ? " " + style : "");
}

function updateStatusChips() {
    setChip("modeChip", "Chế độ: " + (currentManualMode ? "MANUAL" : "AUTO"), currentManualMode ? "warn" : "ok");
    setChip("powerChip", "Nguồn: " + (powerEnabled ? "BẬT" : "TẮT"), powerEnabled ? "ok" : "off");
    setChip("relay1Chip", "Relay 1 (Quạt): " + (relayTempState ? "BẬT" : "TẮT"), relayTempState ? "ok" : "off");
    setChip("relay2Chip", "Relay 2 (Bơm): " + (relayHumiState ? "BẬT" : "TẮT"), relayHumiState ? "ok" : "off");
    setChip("relay3Chip", "Relay 3 (Còi): " + (relayPumpState ? "BẬT" : "TẮT"), relayPumpState ? "ok" : "off");
}

function showToast(message) {
    var toast = document.getElementById("toast");
    if (!toast) return;
    toast.textContent = message;
    toast.classList.remove("hidden");
    toast.classList.add("show");
    setTimeout(function () {
        toast.classList.remove("show");
        toast.classList.add("hidden");
    }, 1800);
}

function setAlert(cardId, active) {
    var card = document.getElementById(cardId);
    if (!card) return;
    card.classList.toggle("alert", active);
}

function updateSensorAlerts(temp, hum, soil) {
    if (!isNaN(temp)) {
        setAlert("tempCard", temp > thresholds[1]);
    }
    if (!isNaN(hum)) {
        setAlert("humCard", hum < thresholds[2]);
    }
    if (!isNaN(soil)) {
        setAlert("soilCard", soil < thresholds[3]);
    }
}

function initWebSocket() {
    setWsStatus("connecting");
    console.log('Đang thử mở kết nối WebSocket...');
    webSocket = new WebSocket(gateway);
    webSocket.onopen = onOpen;
    webSocket.onclose = onClose;
    webSocket.onmessage = onMessage;
}

function onOpen() {
    setWsStatus("connected");
    webSocket.send("getValues")
    console.log('Đã mở kết nối');
}

function onClose() {
    setWsStatus("closed");
    console.log('Kết nối đã đóng');
    setTimeout(initWebSocket , 2000);
}

function onMessage(event) {
    let sensorRes = JSON.parse(event.data);

    // Nếu gói tin là sensor values (temperature, humidity, soilMoisture, rainSensor)
    if (sensorRes.temperature !== undefined) {
        console.log("Nhiệt độ: " , sensorRes.temperature);
        console.log("Độ ẩm KK: " , sensorRes.humidity);
        console.log("Độ ẩm đất: " , sensorRes.soilMoisture);
        console.log("Mưa: " , sensorRes.rainSensor);
        
        document.getElementById("temperature").innerHTML = sensorRes.temperature;
        document.getElementById("humidity").innerHTML = sensorRes.humidity;
        document.getElementById("soilMoisture").innerHTML = sensorRes.soilMoisture || "--";
        document.getElementById("rainSensor").innerHTML = (sensorRes.rainSensor === 1 || sensorRes.rainSensor === true) ? "Có" : "Không";
        
        updateSensorAlerts(Number(sensorRes.temperature), Number(sensorRes.humidity), Number(sensorRes.soilMoisture));
        updateLastUpdate();
    }

    // Nếu gói tin là slider values (sensor1..3)
    if (sensorRes.sensor1 !== undefined || sensorRes.sensor2 !== undefined || sensorRes.sensor3 !== undefined) {
        if (sensorRes.sensor1 !== undefined) {
            syncThresholdFromServer(1, sensorRes.sensor1);
        }
        if (sensorRes.sensor2 !== undefined) {
            syncThresholdFromServer(2, sensorRes.sensor2);
        }
        if (sensorRes.sensor3 !== undefined) {
            syncThresholdFromServer(3, sensorRes.sensor3);
        }
    }

    if (sensorRes.relay1 !== undefined) {
        relayTempState = (sensorRes.relay1 === true || sensorRes.relay1 === 1 || sensorRes.relay1 === "1");
        updateRelayButtonState(1, sensorRes.relay1);
    }
    if (sensorRes.relay2 !== undefined) {
        relayHumiState = (sensorRes.relay2 === true || sensorRes.relay2 === 1 || sensorRes.relay2 === "1");
        updateRelayButtonState(2, sensorRes.relay2);
    }
    if (sensorRes.relay3 !== undefined) {
        relayPumpState = (sensorRes.relay3 === true || sensorRes.relay3 === 1 || sensorRes.relay3 === "1");
        updateRelayButtonState(3, sensorRes.relay3);
    }
    if (sensorRes.manualMode !== undefined) {
        updateModeButton(sensorRes.manualMode);
    }
    if (sensorRes.powerEnabled !== undefined) {
        powerEnabled = (sensorRes.powerEnabled === true || sensorRes.powerEnabled === 1 || sensorRes.powerEnabled === "1");
    }

    if (sensorRes.logic) {
        renderLogicPanel(sensorRes.logic);
    }
    if (sensorRes.config) {
        automationConfig = sensorRes.config;
        renderConfigControls();
    }
    if (sensorRes.notes) {
        renderThresholdNotes(sensorRes.notes);
    }

    updateStatusChips();
}

function toggleRelay(relayNumber) {
    webSocket.send("relay" + relayNumber);
}

function toggleMode() {
    if (!webSocket) return;
    if (currentManualMode) {
        webSocket.send("modeAuto");
    } else {
        webSocket.send("modeManual");
    }
}

function updateRelayButtonState(relayNumber, isOn) {
    var btn = document.getElementById("relay" + relayNumber + "Btn");
    if (!btn) return;
    var active = (isOn === true || isOn === 1 || isOn === "1");
    btn.classList.toggle("active", active);
    btn.textContent = "Relay " + relayNumber + ": " + (active ? "BẬT" : "TẮT");
    updateRelayStatusText(relayNumber, active);
    updateStatusChips();
}

function updateModeButton(isManual) {
    currentManualMode = (isManual === true || isManual === 1 || isManual === "1");
    var btn = document.getElementById("modeBtn");
    if (!btn) return;
    if (currentManualMode) {
        btn.textContent = "Chế độ: MANUAL";
        btn.classList.add("manual");
    } else {
        btn.textContent = "Chế độ: AUTO";
        btn.classList.remove("manual");
    }
    updateStatusChips();
}

function updateRelayStatusText(relayNumber, active) {
    var statusMap = {
        1: { id: "fanStatus" },    // Relay 1 = Quạt (Fan)
        2: { id: "pumpStatus" },   // Relay 2 = Bơm (Pump)
        3: { id: "alarmStatus" }   // Relay 3 = Còi (Buzzer)
    };

    var target = statusMap[relayNumber];
    if (!target) return;
    var el = document.getElementById(target.id);
    if (!el) return;

    el.textContent = active ? "Đang bật" : "Đang tắt";
    el.classList.toggle("status-on", active);
    el.classList.toggle("status-off", !active);
}

function previewSliderValue(element) {
    var sliderNumber = parseInt(extractSensorNumber(element.id), 10);
    if (!sliderNumber) return;
    var sliderValue = element.value;
    updateThresholdDisplay(sliderNumber, sliderValue, true);
}

function commitSliderChange(element) {
    var sliderNumber = parseInt(extractSensorNumber(element.id), 10);
    if (!sliderNumber) return;
    applyThresholdValue(sliderNumber, element.value);
}

function handleThresholdInput(sensorNumber, rawValue) {
    if (rawValue === undefined || rawValue === null || rawValue === "") {
        return;
    }
    applyThresholdValue(sensorNumber, rawValue);
}

function handleThresholdKey(event, sensorNumber) {
    if (event.key === "Enter") {
        event.preventDefault();
        handleThresholdInput(sensorNumber, event.target.value);
        event.target.blur();
    }
}

function applyThresholdValue(sensorNumber, rawValue) {
    var numericValue = parseFloat(rawValue);
    if (isNaN(numericValue)) return;
    numericValue = clampValue(sensorNumber, numericValue);
    numericValue = normalizeThresholdValue(sensorNumber, numericValue);
    thresholds[sensorNumber] = numericValue;

    var slider = document.getElementById("slider" + sensorNumber);
    if (slider) {
        slider.value = numericValue;
    }
    updateThresholdDisplay(sensorNumber, numericValue, true);
    sendThresholdToServer(sensorNumber, numericValue);
    showToast("Đã gửi ngưỡng " + sensorNumber + ": " + numericValue);
    var currentTemp = parseFloat(document.getElementById("temperature").innerHTML);
    var currentHum = parseFloat(document.getElementById("humidity").innerHTML);
    var currentSoil = parseFloat(document.getElementById("soilMoisture").innerHTML);
    updateSensorAlerts(currentTemp, currentHum, currentSoil);
}

function updateThresholdDisplay(sensorNumber, value, forceInputUpdate) {
    if (forceInputUpdate === undefined) {
        forceInputUpdate = false;
    }
    var formattedValue = formatThresholdValue(sensorNumber, value);
    var display = document.getElementById("sensor" + sensorNumber);
    if (display) {
        display.innerHTML = formattedValue;
    }
    var input = document.getElementById("thresholdInput" + sensorNumber);
    if (input && (forceInputUpdate || document.activeElement !== input)) {
        input.value = formattedValue;
    }
}

function syncThresholdFromServer(sensorNumber, value) {
    var slider = document.getElementById("slider" + sensorNumber);
    var numericValue = parseFloat(value);
    var effectiveValue = isNaN(numericValue) ? value : numericValue;
    if (!isNaN(numericValue)) {
        thresholds[sensorNumber] = numericValue;
    }
    if (slider) {
        slider.value = effectiveValue;
    }
    updateThresholdDisplay(sensorNumber, effectiveValue, true);
    var currentTemp = parseFloat(document.getElementById("temperature").innerHTML);
    var currentHum = parseFloat(document.getElementById("humidity").innerHTML);
    var currentSoil = parseFloat(document.getElementById("soilMoisture").innerHTML);
    updateSensorAlerts(currentTemp, currentHum, currentSoil);
}

function clampValue(sensorNumber, value) {
    var range = thresholdRanges[sensorNumber];
    if (!range) return value;
    if (value < range.min) return range.min;
    if (value > range.max) return range.max;
    return value;
}

function extractSensorNumber(identifier) {
    var match = identifier.match(/(\d+)$/);
    return match ? match[1] : "";
}

function sendThresholdToServer(sensorNumber, value) {
    if (!webSocket || webSocket.readyState !== WebSocket.OPEN) {
        console.warn("WebSocket chưa sẵn sàng để gửi giá trị ngưỡng.");
        return;
    }
    webSocket.send(sensorNumber + "s" + value);
}

function initTheme() {
    const saved = localStorage.getItem("theme");
    if (saved === "dark") {
        document.body.classList.add("dark");
        updateThemeLabel();
    }
}

function toggleTheme() {
    document.body.classList.toggle("dark");
    const isDark = document.body.classList.contains("dark");
    localStorage.setItem("theme", isDark ? "dark" : "light");
    updateThemeLabel();
}

function updateThemeLabel() {
    const btn = document.getElementById("themeToggle");
    if (!btn) return;
    const isDark = document.body.classList.contains("dark");
    btn.textContent = isDark ? "Light mode" : "Dark mode";
}

function renderLogicPanel(logicData) {
    if (!logicData) return;
    renderDeviceRules("fan", logicData.fan);
    renderDeviceRules("pump", logicData.pump);
    renderDeviceRules("buzzer", logicData.buzzer);
    renderDeviceRules("dome", logicData.dome);

    updateLogicState("fan", relayTempState);
    updateLogicState("pump", relayHumiState);
    updateLogicState("buzzer", relayPumpState);
    if (logicData.dome) {
        updateDomeState(logicData.dome);
    }
}

function renderDeviceRules(deviceKey, deviceData) {
    var list = document.getElementById(deviceKey + "Rules");
    if (!list) return;
    list.innerHTML = "";
    var rules = normalizeCollection(deviceData ? deviceData.rules : null);
    if (rules.length === 0) {
        var empty = document.createElement("li");
        empty.className = "logic-item empty";
        empty.textContent = "Không có dữ liệu";
        list.appendChild(empty);
        return;
    }
    rules.forEach(function (rule) {
        var li = document.createElement("li");
        var active = toBoolean(rule.met);
        li.className = "logic-item" + (active ? " met" : "");
        var text = document.createElement("span");
        text.textContent = rule.text || "";
        var badge = document.createElement("span");
        badge.className = "logic-badge";
        badge.textContent = active ? "ĐANG THỎA" : "CHƯA";
        li.appendChild(text);
        li.appendChild(badge);
        list.appendChild(li);
    });
}

function updateLogicState(key, isActive) {
    var el = document.getElementById(key + "LogicState");
    if (!el) return;
    var active = toBoolean(isActive);
    el.textContent = active ? "Đang bật" : "Đang tắt";
    el.classList.toggle("active", active);
    el.classList.toggle("inactive", !active);
}

function updateDomeState(domeData) {
    var el = document.getElementById("domeLogicState");
    if (!el || !domeData) return;
    var isOpen = toBoolean(domeData.open);
    el.textContent = isOpen ? "Mở để thông thoáng" : "Đóng để che mưa";
    el.classList.toggle("active", isOpen);
    el.classList.toggle("inactive", !isOpen);
}

function renderConfigControls() {
    var root = document.getElementById("configControls");
    if (!root) return;
    root.innerHTML = "";
    if (!automationConfig || Object.keys(automationConfig).length === 0) {
        var empty = document.createElement("div");
        empty.className = "logic-item empty";
        empty.textContent = "Chưa có dữ liệu config từ ESP32";
        root.appendChild(empty);
        return;
    }

    var tabs = document.createElement("div");
    tabs.className = "cfg-tabs";
    configDevices.forEach(function (device) {
        var btn = document.createElement("button");
        btn.className = "cfg-tab" + (selectedConfigDevice === device.key ? " active" : "");
        btn.textContent = device.label;
        btn.onclick = function () {
            selectedConfigDevice = device.key;
            renderConfigControls();
        };
        tabs.appendChild(btn);
    });
    root.appendChild(tabs);

    var list = document.createElement("div");
    list.className = "cfg-rules";
    configFields.filter(function (field) {
        return field.device === selectedConfigDevice;
    }).forEach(function (field) {
        var row = document.createElement("div");
        row.className = "cfg-rule-row";

        var name = document.createElement("div");
        name.className = "cfg-rule-name";
        name.textContent = field.label;

        var controls = document.createElement("div");
        controls.className = "cfg-rule-controls";

        if (field.isBool) {
            var toggle = document.createElement("button");
            var boolValue = toBoolean(automationConfig[field.key]) ? 1 : 0;
            toggle.className = "cfg-step-btn cfg-toggle " + (boolValue ? "on" : "off");
            toggle.textContent = boolValue ? "ON" : "OFF";
            toggle.onclick = function () {
                sendConfigField(field.key, boolValue === 1 ? 0 : 1);
            };
            controls.appendChild(toggle);
        } else {
            var currentValue = parseInt(automationConfig[field.key], 10);
            if (isNaN(currentValue)) currentValue = field.min;

            var minus = document.createElement("button");
            minus.className = "cfg-step-btn";
            minus.textContent = "-";
            minus.onclick = function () {
                sendConfigField(field.key, Math.max(field.min, currentValue - 1));
            };

            var valueInput = document.createElement("input");
            valueInput.className = "cfg-value-input";
            valueInput.type = "number";
            valueInput.min = field.min;
            valueInput.max = field.max;
            valueInput.step = "1";
            valueInput.value = currentValue;
            valueInput.onchange = function () {
                var v = parseInt(valueInput.value, 10);
                if (isNaN(v)) v = currentValue;
                v = Math.max(field.min, Math.min(field.max, v));
                valueInput.value = v;
                sendConfigField(field.key, v);
            };

            var plus = document.createElement("button");
            plus.className = "cfg-step-btn";
            plus.textContent = "+";
            plus.onclick = function () {
                sendConfigField(field.key, Math.min(field.max, currentValue + 1));
            };

            controls.appendChild(minus);
            controls.appendChild(valueInput);
            controls.appendChild(plus);
        }

        row.appendChild(name);
        row.appendChild(controls);
        list.appendChild(row);
    });
    root.appendChild(list);
}

function sendConfigField(key, value) {
    if (!webSocket || webSocket.readyState !== WebSocket.OPEN) {
        console.warn("WebSocket chưa sẵn sàng để gửi cấu hình.");
        return;
    }
    webSocket.send("cfg:" + key + ":" + value);
    showToast("Đã cập nhật " + key + " = " + value);
}

function renderThresholdNotes(notes) {
    var list = document.getElementById("thresholdNotes");
    if (!list) return;
    list.innerHTML = "";
    var noteList = normalizeCollection(notes);
    if (noteList.length === 0) {
        var empty = document.createElement("li");
        empty.className = "logic-item empty";
        empty.textContent = "Chưa có dữ liệu";
        list.appendChild(empty);
        return;
    }

    noteList.forEach(function (note) {
        var li = document.createElement("li");
        li.className = "logic-item";
        li.textContent = note;
        list.appendChild(li);
    });
}

function normalizeCollection(collection) {
    if (!collection) return [];
    if (Array.isArray(collection)) return collection;
    if (typeof collection === "object") {
        return Object.keys(collection)
            .sort(function (a, b) { return Number(a) - Number(b); })
            .map(function (k) { return collection[k]; });
    }
    return [];
}

function toBoolean(value) {
    return value === true || value === 1 || value === "1";
}

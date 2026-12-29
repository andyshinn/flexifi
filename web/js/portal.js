let ws = null;
let scanInProgress = false;

// The page may set flexifiWsPath before this script. An empty path means the server has no
// WebSocket, and the page polls /status instead.
const wsPath = window.flexifiWsPath === undefined ? '/ws' : window.flexifiWsPath;

// A parameter may be called "status" or "networks" too, and its field can come first in the page.
function getPanel(id) {
    return document.querySelector('div#' + id);
}

function initWebSocket() {
    if (!wsPath) return;
    if ('WebSocket' in window) {
        console.log('Initializing WebSocket connection...');
        ws = new WebSocket('ws://' + window.location.host + wsPath);
        ws.onopen = function() { 
            console.log('✅ WebSocket connected successfully'); 
        };
        ws.onmessage = function(event) { 
            console.log('📨 WebSocket message received:', event.data);
            handleWebSocketMessage(event.data); 
        };
        ws.onclose = function() { 
            console.log('❌ WebSocket disconnected, reconnecting...'); 
            setTimeout(initWebSocket, 5000); 
        };
        ws.onerror = function(error) { 
            console.log('⚠️ WebSocket error:', error); 
        };
    } else {
        console.log('⚠️ WebSocket not supported by browser');
    }
}

function handleWebSocketMessage(data) {
    try {
        const msg = JSON.parse(data);
        console.log('📥 WebSocket message received:', msg);
        
        if (msg.type === 'scan_complete') {
            if (msg.data.refresh_networks) {
                // New approach: refresh networks from API instead of receiving via WebSocket
                console.log('🔄 Received refresh signal, fetching networks from API...');
                loadNetworksFromAPI();
            } else if (msg.data.networks) {
                // Legacy fallback for direct network data
                updateNetworks(msg.data.networks);
            }
            scanInProgress = false;
            updateScanButton(false); // Re-enable scan button
        } else if (msg.type === 'status_update') {
            updateStatus(msg.data.status, msg.data.message);
        } else if (msg.hasOwnProperty('success')) {
            // Handle scan response (success/failure/throttled)
            console.log('📋 WebSocket scan response:', msg);
            
            if (msg.success) {
                console.log('✅ Scan initiated via WebSocket');
                // Keep scanning state - wait for scan_complete
            } else {
                // Scan failed or throttled
                console.log('⚠️ Scan failed via WebSocket:', msg.message);
                scanInProgress = false;
                updateScanButton(false); // Re-enable button
                
                if (msg.message && msg.message.includes('throttle')) {
                    updateStatus('throttled', msg.message);
                } else {
                    updateStatus('error', msg.message || 'Scan failed');
                }
                // Don't clear networks on scan failure - preserve existing results
            }
        }
    } catch (e) {
        console.error('Error parsing WebSocket message:', e);
    }
}

function scanNetworks() {
    if (scanInProgress) {
        console.log('⚠️ Scan already in progress, ignoring request');
        return;
    }
    
    console.log('🔍 Starting network scan...');
    scanInProgress = true;
    updateScanButton(true); // Disable and show spinner
    updateStatus('scanning', 'Scanning for networks...');
    
    // Clear network list immediately when scan starts and ensure it's visible
    const networksList = getPanel('networks');
    const manualForm = document.getElementById('manualConnectForm');
    const toggleBtn = document.getElementById('manualToggleBtn');
    
    networksList.style.display = 'block';
    if (manualForm) manualForm.style.display = 'none'; // Only the modern template has these two
    if (toggleBtn) toggleBtn.textContent = 'Enter Manually';
    updateNetworks([], true); // Pass isScanning=true to show scanning message
    
    if (ws && ws.readyState === WebSocket.OPEN) {
        console.log('📤 Sending scan request via WebSocket');
        ws.send(JSON.stringify({action: 'scan'}));
    } else {
        console.log('📤 WebSocket not available, using HTTP fetch');
        fetch('/scan')
            .then(response => {
                console.log('📡 Scan response status:', response.status);
                return response.json();
            })
            .then(data => {
                console.log('📋 Scan data received:', data);
                if (!wsPath && data.success) {
                    waitForScan();
                    return;
                }
                scanInProgress = false;
                updateScanButton(false); // Re-enable button
                
                if (data.success && data.data) {
                    console.log('✅ Scan successful, updating networks with:', data.data);
                    updateNetworks(data.data);
                } else if (data.message && data.message.includes('throttle')) {
                    // Handle throttled response
                    console.log('⏳ Scan throttled:', data.message);
                    if (!wsPath) loadNetworksFromAPI();
                    updateStatus('throttled', data.message);
                    // Don't clear networks when throttled - preserve existing results
                } else {
                    console.log('⚠️ Scan response missing data or failed');
                    updateStatus('error', data.message || 'Scan failed');
                    // Don't clear networks on error - preserve existing results
                }
            })
            .catch(error => {
                console.error('❌ Scan error:', error);
                scanInProgress = false;
                updateScanButton(false); // Re-enable button
                updateStatus('error', 'Scan failed. Please try again.');
                // Don't clear networks on error - preserve existing results
            });
    }
}

function waitForScan() {
    fetchJson('/status')
        .then(status => {
            if (status.scan_in_progress) {
                setTimeout(waitForScan, 1000);
                return;
            }
            scanInProgress = false;
            updateScanButton(false);
            loadNetworksFromAPI();
        })
        .catch(() => setTimeout(waitForScan, 1000)); // The radio may be off this channel
}

function updateScanButton(scanning) {
    const scanBtn = document.getElementById('scanBtn');
    const scanBtnText = document.getElementById('scanBtnText');
    const scanSpinner = document.getElementById('scanSpinner');
    if (!scanBtn) return;
    
    if (scanning) {
        scanBtn.disabled = true;
        scanBtnText.style.display = 'none';
        scanSpinner.style.display = 'inline-block';
    } else {
        scanBtn.disabled = false;
        scanBtnText.style.display = 'inline-block';
        scanSpinner.style.display = 'none';
    }
}

function showManualForm() {
    const manualForm = document.getElementById('manualConnectForm');
    const toggleBtn = document.getElementById('manualToggleBtn');
    const networksList = getPanel('networks');
    
    if (manualForm.style.display === 'none') {
        manualForm.style.display = 'block';
        if (toggleBtn) toggleBtn.textContent = 'Hide Manual Entry';
        // Hide network list when manual entry is shown
        networksList.style.display = 'none';
    } else {
        manualForm.style.display = 'none';
        if (toggleBtn) toggleBtn.textContent = 'Enter Manually';
        // Show network list when manual entry is hidden
        networksList.style.display = 'block';
    }
}

function revealConnectForm() {
    const manualForm = document.getElementById('manualConnectForm');
    if (manualForm && manualForm.style.display === 'none') showManualForm();
}

// Only the modern template gives its form an id.
function getConnectForm() {
    return document.getElementById('connectForm') || document.getElementById('ssid').form;
}

// A parameter may have the name of a form method, and then form.name is that field.
function callForm(form, method, ...args) {
    return HTMLFormElement.prototype[method].apply(form, args);
}

// The setup network is away for a moment when the device connects, and a request can then hang.
function fetchJson(url, options) {
    const abort = new AbortController();
    const timer = setTimeout(() => abort.abort(), 5000);
    return fetch(url, Object.assign({signal: abort.signal}, options))
        .then(response => response.json())
        .finally(() => clearTimeout(timer));
}

function connectToWiFi() {
    const form = getConnectForm();
    if (form && !callForm(form, 'checkValidity')) {
        revealConnectForm(); // The browser cannot point at a field that is hidden
        callForm(form, 'reportValidity');
        return;
    }
    
    const ssid = document.getElementById('ssid').value;
    const password = document.getElementById('password').value;
    
    if (!ssid) {
        alert('Please enter a network name');
        return;
    }
    
    updateStatus('connecting', 'Connecting to ' + ssid + '...');
    
    const data = new URLSearchParams();
    data.append('ssid', ssid);
    data.append('password', password);
    
    // Add custom parameters to form data
    if (form) {
        const formData = new FormData(form);
        // Browsers leave out unchecked boxes, but the device keeps the value of a missing field
        callForm(form, 'querySelectorAll', 'input[type="checkbox"]').forEach(box => {
            if (box.name && !box.checked && !box.matches(':disabled') && !formData.has(box.name)) {
                formData.append(box.name, '0');
            }
        });
        for (let [key, value] of formData.entries()) {
            if (key !== 'ssid' && key !== 'password') {
                data.append(key, value);
            }
        }
    }
    
    fetchJson('/connect', {
        method: 'POST',
        body: data
    })
    .then(data => {
        if (data.success && !wsPath) {
            waitForConnection(ssid, Date.now() + 60000);
        } else if (data.success) {
            updateStatus('connected', 'Connected successfully!');
            setTimeout(() => {
                window.location.href = '/';
            }, 3000);
        } else {
            updateStatus('failed', 'Connection failed: ' + data.message);
        }
    })
    .catch(error => {
        console.error('Connection error:', error);
        if (!wsPath) {
            waitForConnection(ssid, Date.now() + 60000); // Only the answer may be lost
            return;
        }
        updateStatus('failed', 'Connection failed');
    });
}

function waitForConnection(ssid, deadline) {
    const again = () => {
        if (Date.now() < deadline) {
            setTimeout(() => waitForConnection(ssid, deadline), 1000);
        } else {
            updateStatus('failed', 'Lost contact with the device. It may have connected to ' + ssid + ': check there, or try again.');
        }
    };
    fetchJson('/status')
        .then(status => {
            const connected = status.connect_state === 'connected' && status.wifi_state === 'connected';
            if (connected && status.ssid !== ssid) {
                updateStatus('failed', 'The device joined another network: ' + status.ssid);
            } else if (connected) {
                updateStatus('connected', 'Connected to ' + ssid + '. New address: http://' + status.ip +
                    '/ (join ' + ssid + ' to open it). This setup network will now close.');
            } else if (status.connect_state === 'failed' || status.connect_state === 'none') {
                updateStatus('failed', 'Could not connect to ' + ssid + '. Check the password and try again.');
            } else {
                again();
            }
        })
        .catch(again); // The setup network moves to the new network's channel while connecting
}

// Resolves with the status once the device has erased its saved networks, and rejects if it could
// not.
function checkReset(result) {
    if (!result.success) throw new Error(result.message);
    return fetchJson('/status')
        .then(status => {
            if (status.reset_state === 'failed') throw new Error('The device could not erase its settings');
            if (status.reset_state === 'pending') {
                return new Promise(resolve => setTimeout(resolve, 500)).then(() => checkReset(result));
            }
            return status;
        });
}

// The form's own reset() goes back to the values from when the page was loaded, which may be older.
function showParameters(form, values) {
    callForm(form, 'querySelectorAll', 'input, select, textarea').forEach(field => {
        if (!Object.prototype.hasOwnProperty.call(values, field.name)) return;
        if (field.type === 'checkbox') {
            field.checked = /^(1|true|yes)$/i.test(values[field.name]);
        } else {
            field.value = values[field.name];
        }
    });
}

function resetConfig() {
    if (confirm('Are you sure you want to reset the configuration?')) {
        fetch('/reset', {method: 'POST'})
            .then(response => wsPath ? null : response.json().then(checkReset))
            .then(status => {
                updateStatus('ready', 'Configuration reset');
                document.getElementById('ssid').value = '';
                document.getElementById('password').value = '';
                
                // A reset keeps the custom parameters, so show their saved values again
                const form = getConnectForm();
                if (form) {
                    callForm(form, 'reset');
                    showParameters(form, (status && status.parameters) || {});
                }
            })
            .catch(error => {
                console.error('Reset error:', error);
                updateStatus('error', 'Reset failed. Please try again.');
            })
            // The button may be far below the status
            .finally(() => getPanel('status').scrollIntoView({block: 'nearest'}));
    }
}

function updateStatus(status, message) {
    const statusEl = getPanel('status');
    statusEl.className = 'status ' + status;
    statusEl.textContent = message || getStatusMessage(status);
}

function getStatusMessage(status) {
    switch(status) {
        case 'scanning': return '🔄 Scanning for networks...';
        case 'connecting': return '⏳ Connecting to network...';
        case 'connected': return '✅ Connected successfully!';
        case 'failed': return '❌ Connection failed';
        case 'error': return '❌ Error occurred';
        case 'throttled': return '⏳ Scan throttled - please wait';
        default: return '🔧 Ready to configure';
    }
}

function createSignalStrengthIndicator(rssi) {
    // Convert RSSI to signal strength (0-5 bars) with granular WiFi ranges
    // 5-bar system provides more detailed signal quality representation
    let strength = 0;
    if (rssi >= -30) strength = 5;      // Exceptional: 5 bars, green (-30 and above)
    else if (rssi >= -50) strength = 4; // Excellent: 4 bars, yellow-green (-50 to -30)
    else if (rssi >= -60) strength = 3; // Good: 3 bars, yellow-orange (-60 to -50)  
    else if (rssi >= -70) strength = 2; // Fair: 2 bars, red-orange (-70 to -60)
    else if (rssi >= -80) strength = 1; // Poor: 1 bar, red (-80 to -70)
    else strength = 0;                  // Very poor: dim bars (below -80)
    
    const colorMap = {
        5: 'GREEN',
        4: 'YELLOW-GREEN', 
        3: 'YELLOW-ORANGE',
        2: 'RED-ORANGE',
        1: 'RED',
        0: 'DIM RED'
    };
    
    console.log('📶 RSSI:', rssi, '→ Strength:', strength, '→ Expected color:', colorMap[strength]);
    
    return '<div class="signal-strength strength-' + strength + '">' +
           '<span class="bar bar-1"></span>' +
           '<span class="bar bar-2"></span>' +
           '<span class="bar bar-3"></span>' +
           '<span class="bar bar-4"></span>' +
           '<span class="bar bar-5"></span>' +
           '</div>';
}

function updateNetworks(networks, isScanning = false) {
    console.log('🔄 Updating networks UI with data:', networks, 'isScanning:', isScanning);
    const networksEl = getPanel('networks');
    
    if (isScanning) {
        // While scanning, show a scanning message instead of "No networks found"
        networksEl.innerHTML = '<p style="color: #92400e;">🔄 Scanning...</p>';
        return;
    }
    
    if (!networks || networks.length === 0) {
        console.log('⚠️ No networks to display');
        networksEl.innerHTML = '<p>No networks found</p>';
        // Update status when no networks found (only if not currently scanning and no important status is showing)
        if (!scanInProgress) {
            const statusEl = getPanel('status');
            const currentStatus = statusEl.className;
            // Don't override error, throttled, or connecting statuses
            if (!currentStatus.includes('error') && !currentStatus.includes('throttled') && !currentStatus.includes('connecting')) {
                updateStatus('ready', 'No networks found. Try scanning again.');
            }
        }
        return;
    }
    
    // Update status when networks are found (always override any previous status)
    updateStatus('ready', 'Select a network or enter manually');
    
    console.log('✅ Building HTML for', networks.length, 'networks');
    let html = '<div class="network-list">';
    networks.forEach(network => {
        const securityIcon = network.secure ? '🔒' : '🔓';
        // Use CSS signal strength indicator instead of emoji
        const signalStrength = createSignalStrengthIndicator(network.rssi || network.signal_strength || -70);
        
        html += '<div class="network-item">';
        html += '<span class="network-name"></span>';
        html += '<span class="network-info">' + securityIcon + ' ' + signalStrength + '</span>';
        html += '</div>';
    });
    html += '</div>';
    networksEl.innerHTML = html;
    // SSIDs are untrusted: set them as text, never as HTML
    networksEl.querySelectorAll('.network-item').forEach((item, i) => {
        const ssid = networks[i].ssid;
        item.querySelector('.network-name').textContent = ssid;
        item.addEventListener('click', () => selectNetwork(ssid));
    });
    console.log('✅ Networks UI updated successfully');
}

function selectNetwork(ssid) {
    console.log('🔗 Network selected:', ssid);
    
    // Fill in the SSID field
    const ssidInput = document.getElementById('ssid');
    if (ssidInput) {
        ssidInput.value = ssid;
    }
    
    revealConnectForm();
    
    // Focus the password input after a brief delay to ensure the form is visible
    setTimeout(() => {
        const passwordInput = document.getElementById('password');
        if (passwordInput) {
            passwordInput.focus();
            // A long list is below the form, and iOS may ignore a focus that comes this late
            passwordInput.scrollIntoView({block: 'center'});
            console.log('🎯 Password field focused');
        }
    }, 100);
    
    // Update status
    updateStatus('ready', 'Enter password for ' + ssid);
}

// Initialize
document.addEventListener('DOMContentLoaded', function() {
    initWebSocket();
    
    // Set up form submission
    const form = document.getElementById('connectForm');
    if (form) {
        callForm(form, 'addEventListener', 'submit', function(e) {
            e.preventDefault();
            connectToWiFi();
        });
    }
    
    // Set up scan button
    const scanBtn = document.getElementById('scanBtn');
    if (scanBtn) {
        scanBtn.addEventListener('click', scanNetworks);
    }
    
    // Set up manual toggle button
    const manualToggleBtn = document.getElementById('manualToggleBtn');
    if (manualToggleBtn) {
        manualToggleBtn.addEventListener('click', showManualForm);
    }
    
    // Set up reset button
    const resetBtn = document.getElementById('resetBtn');
    if (resetBtn) {
        resetBtn.addEventListener('click', resetConfig);
    }
    
    // Load initial networks from server-side scan (if available)
    loadInitialNetworks();
    
    // If no networks are shown, do a scan
    setTimeout(function() {
        const networksEl = getPanel('networks');
        if (!networksEl.innerHTML || networksEl.innerHTML.trim() === '' || 
            networksEl.innerHTML.includes('Scanning for networks')) {
            scanNetworks();
        }
    }, 500);
});

function loadNetworksFromAPI() {
    console.log('🔄 Loading networks from API...');
    
    fetch('/networks.json')
        .then(response => {
            console.log('📡 networks.json response status:', response.status);
            return response.json();
        })
        .then(data => {
            console.log('📋 networks.json data received:', data);
            
            if (data.networks && data.networks.length > 0) {
                console.log('✅ Found', data.networks.length, 'networks, updating UI...');
                updateNetworks(data.networks);
                if (!scanInProgress) {
                    updateStatus('ready', 'Select a network or enter manually');
                }
            } else {
                console.log('ℹ️ No networks found');
                updateNetworks([]);
                if (!scanInProgress) {
                    updateStatus('ready', 'No networks found. Try scanning again.');
                }
            }
        })
        .catch(error => {
            console.log('❌ Error loading networks from API:', error);
            if (!scanInProgress) {
                updateStatus('ready', 'Click "Scan Networks" to find WiFi networks');
            }
        });
}

function loadInitialNetworks() {
    console.log('🔄 Loading initial networks and status...');
    
    // First check status to see if scan is in progress
    fetchJson('/status')
        .then(statusData => {
            console.log('📊 Status data received:', statusData);
            
            if (statusData.scan_in_progress) {
                console.log('🔄 Scan is in progress, showing scan state...');
                scanInProgress = true;
                updateScanButton(true);
                updateStatus('scanning', 'Scanning for networks...');
                if (!wsPath) {
                    updateNetworks([], true);
                    waitForScan();
                    return;
                }
            }
            
            // Load networks from API
            loadNetworksFromAPI();
        })
        .catch(error => {
            console.log('❌ Error loading initial data:', error);
            if (!scanInProgress) {
                updateStatus('ready', 'Click "Scan Networks" to find WiFi networks');
            }
        });
}
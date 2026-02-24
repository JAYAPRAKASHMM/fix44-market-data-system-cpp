const socket = new WebSocket('ws://localhost:9002');
const statusEl = document.querySelector('#status span');

socket.onopen = () => {
    statusEl.textContent = 'Connected';
    statusEl.className = 'connected';
    console.log('WebSocket connected');
};

socket.onclose = () => {
    statusEl.textContent = 'Disconnected';
    statusEl.className = 'disconnected';
    console.log('WebSocket disconnected');
};

socket.onerror = (error) => {
    console.error('WebSocket error:', error);
};

socket.onmessage = (event) => {
    try {
        const data = JSON.parse(event.data);
        const row = document.getElementById(data.symbol);
        
        if (row) {
            const bidEl = row.querySelector('.bid');
            const askEl = row.querySelector('.ask');
            const lastUpdateEl = row.querySelector('.last-update');

            // Add simple color flash effect
            updatePrice(bidEl, data.bid);
            updatePrice(askEl, data.ask);
            
            const date = new Date(data.timestamp * 1000);
            lastUpdateEl.textContent = date.toLocaleTimeString();
        }
    } catch (err) {
        console.error('Error parsing WebSocket message:', err);
    }
};

function updatePrice(el, newPrice) {
    const oldPrice = parseFloat(el.textContent);
    const priceStr = newPrice.toFixed(5);
    
    if (el.textContent !== priceStr) {
        el.textContent = priceStr;
        if (!isNaN(oldPrice)) {
            el.className = 'price ' + (newPrice > oldPrice ? 'up' : 'down');
            // Remove the color class after a short animation period if desired, 
            // but for simple implementation we just leave it until the next update.
        }
    }
}

#include "imgui.h"
#include "imgui_impl_glfw.h"
#include "imgui_impl_opengl3.h"
#include "implot.h"
#include "implot_internal.h"
#include <GLFW/glfw3.h>
#include <iostream>
#include <memory>
#include <vector>
#include <random>
#include <chrono>
#include <thread>
#include <cmath>
#include <deque>
#include <algorithm>
#include <mutex>
#include <shared_mutex>
#include <atomic>
#include <condition_variable>
#include <sstream>

// Structure to hold candlestick data
struct Candlestick {
    double open;
    double high;
    double low;
    double close;
    double volume;
    int timeIndex;
    
    Candlestick() : open(100.0), high(100.0), low(100.0), close(100.0), volume(0.0), timeIndex(0) {}
    
    Candlestick(double o, double h, double l, double c, double v, int t) 
        : open(o), high(h), low(l), close(c), volume(v), timeIndex(t) {}
    
    bool isBullish() const { return close > open; }
    double getBodyHigh() const { return std::max(open, close); }
    double getBodyLow() const { return std::min(open, close); }
    double getBodyLength() const { return std::abs(close - open); }
    double getWickTop() const { return high - getBodyHigh(); }
    double getWickBottom() const { return getBodyLow() - low; }
    double getTotalRange() const { return high - low; }
};

// Market simulator that generates realistic price movements
class MarketSimulator {
private:
    double currentPrice;
    double trend;
    double volatility;
    std::mt19937 rng;
    std::uniform_real_distribution<double> noiseDist;
    std::normal_distribution<double> moveDist;
    
    // Candlestick generation parameters
    double currentOpen;
    double currentHigh;
    double currentLow;
    double currentVolume;
    std::chrono::steady_clock::time_point candleStartTime;
    bool candleActive;
    
public:
    MarketSimulator() : rng(std::chrono::steady_clock::now().time_since_epoch().count()) {
        currentPrice = 100.0;
        trend = 0.0;
        volatility = 0.5;
        noiseDist = std::uniform_real_distribution<double>(-0.2, 0.2);
        moveDist = std::normal_distribution<double>(0.0, 1.0);
        
        resetCandle();
    }
    
    void resetCandle() {
        currentOpen = currentPrice;
        currentHigh = currentPrice;
        currentLow = currentPrice;
        currentVolume = 0;
        candleStartTime = std::chrono::steady_clock::now();
        candleActive = true;
    }
    
    void updateMarket(double timeStepSeconds = 0.016) { // ~60 FPS
        // Random walk with momentum and occasional shocks
        double priceChange = trend * timeStepSeconds * 2.0;
        
        // Add random noise
        priceChange += moveDist(rng) * volatility * std::sqrt(timeStepSeconds);
        
        // Occasional volatility spikes (market events)
        if (noiseDist(rng) > 0.95) {
            volatility = std::min(volatility + 0.5, 3.0);
            priceChange += moveDist(rng) * 2.0;
        } else {
            // Mean-reverting volatility
            volatility = volatility * 0.995 + 0.5 * 0.005;
        }
        
        // Update price
        currentPrice += priceChange;
        
        // Keep price positive
        currentPrice = std::max(currentPrice, 0.01);
        
        // Update trend slowly
        trend = trend * 0.99 + priceChange * 0.01;
        
        // Update current candle extremes
        currentHigh = std::max(currentHigh, currentPrice);
        currentLow = std::min(currentLow, currentPrice);
        
        // Simulate volume (higher volume during big moves)
        currentVolume += std::abs(priceChange) * 1000 + 100;
    }
    
    bool isCandleComplete(double candleDurationSeconds = 5.0) {
        if (!candleActive) return false;
        
        auto now = std::chrono::steady_clock::now();
        double elapsed = std::chrono::duration<double>(now - candleStartTime).count();
        
        if (elapsed >= candleDurationSeconds) {
            return true;
        }
        return false;
    }
    
    Candlestick completeCurrentCandle() {
        Candlestick candle(currentOpen, currentHigh, currentLow, currentPrice, currentVolume, 0);
        candleActive = false;
        return candle;
    }
    
    void startNewCandle() {
        resetCandle();
    }

    Candlestick getCurrentLiveCandle(int timeIndex) const {
        return Candlestick(currentOpen, currentHigh, currentLow, currentPrice, currentVolume, timeIndex);
    }
    
    double getCurrentPrice() const { return currentPrice; }
    double getCurrentHigh() const { return currentHigh; }
    double getCurrentLow() const { return currentLow; }
    double getCurrentOpen() const { return currentOpen; }
    bool isCandleActive() const { return candleActive; }
};

// Custom candlestick plotter for ImPlot
class CandlestickPlotter {
private:
    std::deque<Candlestick> candles;
    int maxCandles;
    double priceMin;
    double priceMax;
    
public:
    CandlestickPlotter(int maxCandlesToKeep = 200) : maxCandles(maxCandlesToKeep) {
        priceMin = 90.0;
        priceMax = 110.0;
    }
    
    void addCandle(const Candlestick& candle) {
        candles.push_back(candle);
        
        // Keep only the last N candles
        while (candles.size() > maxCandles) {
            candles.pop_front();
        }
        
        // Update price range for auto-scaling
        updatePriceRange();
    }
    
    void updatePriceRange() {
        if (candles.empty()) return;
        
        priceMin = candles[0].low;
        priceMax = candles[0].high;
        
        for (const auto& candle : candles) {
            priceMin = std::min(priceMin, candle.low);
            priceMax = std::max(priceMax, candle.high);
        }
        
        // Add padding
        double padding = (priceMax - priceMin) * 0.15;
        priceMin -= padding;
        priceMax += padding;
    }
    
    void plotCandlesticks(const Candlestick* liveCandle = nullptr, double xMin = -1, double xMax = -1) {
        if (candles.empty()) return;
        
        ImDrawList* drawList = ImPlot::GetPlotDrawList();
        
        // Determine which candles to plot based on visible range
        size_t startIdx = 0;
        size_t endIdx = candles.size();
        
        if (xMin >= 0 && xMax >= 0) {
            startIdx = std::max((size_t)0, (size_t)std::floor(xMin));
            endIdx = std::min((size_t)candles.size(), (size_t)std::ceil(xMax));
        }
        
        float candleWidthPx = 8.0f;
        
        // Plot each candlestick
        for (size_t i = startIdx; i < endIdx; i++) {
            const auto& candle = candles[i];
            double x = (double)i;
            
            // Convert data coordinates to pixel coordinates
            ImVec2 highPixel = ImPlot::PlotToPixels(ImVec2(x, candle.high));
            ImVec2 lowPixel = ImPlot::PlotToPixels(ImVec2(x, candle.low));
            ImVec2 bodyTopPixel = ImPlot::PlotToPixels(ImVec2(x, candle.getBodyHigh()));
            ImVec2 bodyBottomPixel = ImPlot::PlotToPixels(ImVec2(x, candle.getBodyLow()));
            
            // Calculate body rectangle
            float bodyLeft  = highPixel.x - candleWidthPx * 0.5f;
            float bodyRight = highPixel.x + candleWidthPx * 0.5f;
            
            // Set color based on bullish/bearish
            ImU32 color;
            if (candle.isBullish()) {
                color = IM_COL32(0, 230, 118, 255); // Green for bullish
            } else {
                color = IM_COL32(255, 82, 82, 255); // Red for bearish
            }
            
            // Draw the wick (line from high to low)
            drawList->AddLine(ImVec2(highPixel.x, highPixel.y), 
                            ImVec2(lowPixel.x, lowPixel.y), 
                            color, 1.5f);
            
            // Draw the body (filled rectangle)
            float topY = std::min(bodyTopPixel.y, bodyBottomPixel.y);
            float botY = std::max(bodyTopPixel.y, bodyBottomPixel.y);
            if (std::abs(botY - topY) < 1.0f) botY = topY + 1.0f;
            
            drawList->AddRectFilled(ImVec2(bodyLeft, topY),
                                  ImVec2(bodyRight, botY),
                                  color);
            
            // Draw body outline
            drawList->AddRect(ImVec2(bodyLeft, topY),
                            ImVec2(bodyRight, botY),
                            IM_COL32(255, 255, 255, 100), 0.0f, 0, 1.0f);
        }

        // Plot live candle if provided
        if (liveCandle != nullptr && (xMin < 0 || candles.size() >= xMin)) {
            size_t i = candles.size();
            const auto& candle = *liveCandle;
            double x = (double)i;
            
            ImVec2 highPixel = ImPlot::PlotToPixels(ImVec2(x, candle.high));
            ImVec2 lowPixel = ImPlot::PlotToPixels(ImVec2(x, candle.low));
            ImVec2 openPixel = ImPlot::PlotToPixels(ImVec2(x, candle.open));
            ImVec2 closePixel = ImPlot::PlotToPixels(ImVec2(x, candle.close));
            
            float bodyLeft  = highPixel.x - candleWidthPx * 0.5f;
            float bodyRight = highPixel.x + candleWidthPx * 0.5f;
            
            bool bullish = candle.close > candle.open;
            
            ImU32 color = bullish 
                ? IM_COL32(0, 230, 118, 180)
                : IM_COL32(255, 82, 82, 180);
            
            // Draw wick
            drawList->AddLine(
                ImVec2(highPixel.x, highPixel.y),
                ImVec2(highPixel.x, lowPixel.y),
                color, 1.5f
            );
            
            float top    = std::min(openPixel.y, closePixel.y);
            float bottom = std::max(openPixel.y, closePixel.y);
            
            if (fabs(top - bottom) < 1.0f)
                bottom = top + 1.0f;
            
            drawList->AddRectFilled(
                ImVec2(bodyLeft, top),
                ImVec2(bodyRight, bottom),
                color
            );
            
            // Add outline for live candle
            drawList->AddRect(ImVec2(bodyLeft, top),
                            ImVec2(bodyRight, bottom),
                            IM_COL32(255, 255, 255, 200), 0.0f, 0, 1.5f);
        }
    }
    
    void plotVolumeBars(double xMin, double xMax) {
        if (candles.empty()) return;
        
        const auto& candles = getCandles();
        
        // Determine which volume bars to plot
        size_t startIdx = std::max((size_t)0, (size_t)std::floor(xMin));
        size_t endIdx = std::min((size_t)candles.size(), (size_t)std::ceil(xMax));
        
        for (size_t i = startIdx; i < endIdx; i++) {
            double x = (double)i;
            ImU32 color = candles[i].isBullish() ? 
                IM_COL32(0, 180, 80, 180) : IM_COL32(180, 50, 50, 180);
            
            double xs[2] = {x - 0.35, x + 0.35};
            double vs[2] = {candles[i].volume, candles[i].volume};
            ImPlot::PlotBars("##vol", xs, vs, 2, 0.7);
        }
    }
    
    const std::deque<Candlestick>& getCandles() const { return candles; }
    double getPriceMin() const { return priceMin; }
    double getPriceMax() const { return priceMax; }
    size_t size() const { return candles.size(); }
};

// Helper function to display candlestick statistics
void displayStatistics(const std::deque<Candlestick>& candles, double currentPrice, double currentOpen) {
    if (candles.empty()) return;
    
    ImGui::Begin("Market Statistics");
    
    const auto& latest = candles.back();
    
    ImGui::Text("Current Market State:");
    ImGui::Separator();
    ImGui::Text("Open:  $%.2f", currentOpen);
    ImGui::Text("Current: $%.2f", currentPrice);
    ImGui::Text("High:  $%.2f", latest.high);
    ImGui::Text("Low:   $%.2f", latest.low);
    ImGui::Text("Close: $%.2f", latest.close);
    ImGui::Text("Volume: %.0f", latest.volume);
    
    // Calculate percentage change
    double change = ((currentPrice - currentOpen) / currentOpen) * 100.0;
    ImGui::Text("Change: %.2f%%", change);
    if (change > 0) {
        ImGui::SameLine();
        ImGui::TextColored(ImVec4(0, 1, 0, 1), "▲");
    } else if (change < 0) {
        ImGui::SameLine();
        ImGui::TextColored(ImVec4(1, 0, 0, 1), "▼");
    }
    
    // Candle analysis
    ImGui::Separator();
    ImGui::Text("Candle Analysis:");
    ImGui::Text("Type: %s", latest.isBullish() ? "Bullish (Green)" : "Bearish (Red)");
    ImGui::Text("Body/Wick Ratio: %.2f", latest.getBodyLength() / latest.getTotalRange());
    
    // Performance statistics
    if (candles.size() > 1) {
        double totalChange = ((candles.back().close - candles.front().open) / candles.front().open) * 100.0;
        ImGui::Text("Total Change (last %zu candles): %.2f%%", candles.size(), totalChange);
    }
    
    // Volatility indicator
    double avgRange = 0;
    for (const auto& candle : candles) {
        avgRange += candle.getTotalRange();
    }
    avgRange /= candles.size();
    ImGui::Text("Avg. Range: $%.2f", avgRange);
    
    // Moving average info
    if (candles.size() >= 10) {
        double ma10 = 0;
        for (size_t i = candles.size() - 10; i < candles.size(); i++) {
            ma10 += candles[i].close;
        }
        ma10 /= 10;
        ImGui::Text("MA-10: $%.2f", ma10);
        ImGui::Text("Price vs MA-10: %.2f%%", ((currentPrice - ma10) / ma10) * 100.0);
    }
    
    ImGui::End();
}

// Main application class
class CandlestickApp {
private:
    GLFWwindow* window;
    MarketSimulator market;
    CandlestickPlotter plotter;
    bool running;
    double lastUpdateTime;
    double candleStartTime;
    int candleCounter;
    
    // New features
    bool showCandlesticks;
    bool showLinePlot;
    bool showVolume;
    int visibleCandles;
    double scrollOffset;
    bool autoScroll;
    float candleDuration;
    
    // Real-time price history for line plot
    std::deque<std::pair<double, double>> priceHistory; // (candle index, price)
    double historyTime;
    
public:
    CandlestickApp() : running(true), lastUpdateTime(0), candleStartTime(0), candleCounter(0),
                       showCandlesticks(true), showLinePlot(true), showVolume(true),
                       visibleCandles(50), scrollOffset(0), autoScroll(true),
                       candleDuration(2.0f), historyTime(0.0) {
        initializeGLFW();
        setupImGui();
    }
    
    ~CandlestickApp() {
        cleanup();
    }
    
    void initializeGLFW() {
        if (!glfwInit()) {
            throw std::runtime_error("Failed to initialize GLFW");
        }
        
        // Set OpenGL version to 3.3
        glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
        glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
        glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
        
        window = glfwCreateWindow(1400, 900, "Candlestick Market Simulator", NULL, NULL);
        if (!window) {
            glfwTerminate();
            throw std::runtime_error("Failed to create window");
        }
        
        glfwMakeContextCurrent(window);
        glfwSwapInterval(1); // Enable vsync
        
        // Setup mouse callbacks
        glfwSetWindowUserPointer(window, this);
    }
    
    void setupImGui() {
        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        ImPlot::CreateContext();
        
        ImGuiIO& io = ImGui::GetIO();
        io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
        
        ImGui_ImplGlfw_InitForOpenGL(window, true);
        ImGui_ImplOpenGL3_Init("#version 330");
        
        // Set ImGui style - Dark theme matching Google Finance style
        ImGui::StyleColorsDark();
        ImGuiStyle& style = ImGui::GetStyle();
        style.WindowRounding = 4.0f;
        style.FrameRounding = 4.0f;
        style.GrabRounding = 4.0f;
        
        ImVec4* colors = style.Colors;
        colors[ImGuiCol_WindowBg] = ImVec4(0.08f, 0.08f, 0.10f, 1.0f);
        colors[ImGuiCol_FrameBg] = ImVec4(0.15f, 0.15f, 0.18f, 1.0f);
        colors[ImGuiCol_Button] = ImVec4(0.20f, 0.20f, 0.25f, 1.0f);
        colors[ImGuiCol_ButtonHovered] = ImVec4(0.30f, 0.30f, 0.35f, 1.0f);
        colors[ImGuiCol_ButtonActive] = ImVec4(0.25f, 0.25f, 0.30f, 1.0f);
    }
    
    void cleanup() {
        ImGui_ImplOpenGL3_Shutdown();
        ImGui_ImplGlfw_Shutdown();
        ImPlot::DestroyContext();
        ImGui::DestroyContext();
        
        glfwDestroyWindow(window);
        glfwTerminate();
    }
    
    void updateMarket(double deltaTime) {
        market.updateMarket(deltaTime);
        historyTime += deltaTime;
        
        // Record price for line plot (every frame for smooth line)
        double candleIndex = (double)candleCounter + (1.0 - (market.isCandleComplete(candleDuration) ? 0 : 
            (std::chrono::duration<double>(std::chrono::steady_clock::now() - 
             std::chrono::steady_clock::time_point()).count() - candleStartTime) / candleDuration));
        
        priceHistory.push_back({candleIndex, market.getCurrentPrice()});
        while (priceHistory.size() > 2000) {
            priceHistory.pop_front();
        }
        
        // Check if current candle is complete
        if (market.isCandleComplete(candleDuration)) {
            // Complete the current candle
            Candlestick newCandle = market.completeCurrentCandle();
            newCandle.timeIndex = candleCounter++;
            plotter.addCandle(newCandle);
            
            // Start a new candle
            market.startNewCandle();
            candleStartTime = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
            
            // Auto-scroll to keep latest candles in view
            if (autoScroll) {
                int totalCandles = (int)plotter.size();
                if (totalCandles > visibleCandles) {
                    scrollOffset = totalCandles - visibleCandles;
                }
            }
        }
    }
    
    void renderControlPanel() {
        ImGui::Begin("Controls", nullptr, ImGuiWindowFlags_NoCollapse);
        
        // Price display
        double currentPrice = market.getCurrentPrice();
        double openPrice = market.getCurrentOpen();
        double change = ((currentPrice - openPrice) / openPrice) * 100.0;
        
        ImGui::Text("Price: "); 
        ImGui::SameLine();
        if (change >= 0) {
            ImGui::TextColored(ImVec4(0.0f, 0.9f, 0.4f, 1.0f), "$%.2f", currentPrice);
            ImGui::SameLine();
            ImGui::TextColored(ImVec4(0.0f, 0.9f, 0.4f, 1.0f), "(+%.2f%%)", change);
        } else {
            ImGui::TextColored(ImVec4(0.9f, 0.2f, 0.2f, 1.0f), "$%.2f", currentPrice);
            ImGui::SameLine();
            ImGui::TextColored(ImVec4(0.9f, 0.2f, 0.2f, 1.0f), "(%.2f%%)", change);
        }
        
        ImGui::Separator();
        
        // Playback controls
        if (ImGui::Button(running ? "Pause" : "Resume", ImVec2(80, 30))) {
            running = !running;
        }
        ImGui::SameLine();
        if (ImGui::Button("Reset", ImVec2(80, 30))) {
            // Reset simulation
            plotter = CandlestickPlotter(200);
            market = MarketSimulator();
            priceHistory.clear();
            historyTime = 0;
            candleCounter = 0;
            scrollOffset = 0;
            candleStartTime = 0;
        }
        
        ImGui::Separator();
        
        // Chart type toggles
        ImGui::Text("Chart Type:");
        ImGui::Checkbox("Candlesticks", &showCandlesticks);
        ImGui::Checkbox("Line Plot", &showLinePlot);
        ImGui::Checkbox("Volume", &showVolume);
        
        ImGui::Separator();
        
        // View controls
        ImGui::Text("View Settings:");
        
        ImGui::Checkbox("Auto-Scroll", &autoScroll);
        
        ImGui::SliderInt("Visible Candles", &visibleCandles, 10, 150);
        
        if (!autoScroll) {
            int maxScroll = std::max(0, (int)plotter.size() - visibleCandles + 1);
            ImGui::SliderInt("Scroll Offset", (int*)&scrollOffset, 0, maxScroll);
        }
        
        ImGui::SliderFloat("Candle Speed (s)", &candleDuration, 0.5f, 10.0f);
        
        ImGui::Separator();
        
        // Stats
        ImGui::Text("Stats:");
        ImGui::Text("Candles: %zu", plotter.size());
        ImGui::Text("Price History: %zu points", priceHistory.size());
        ImGui::Text("High: $%.2f  Low: $%.2f", plotter.getPriceMax(), plotter.getPriceMin());
        
        ImGui::End();
    }
    
    void renderMainChart() {
        ImGui::Begin("Candlestick Chart", nullptr, 
            ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoScrollbar);
        
        ImVec2 avail = ImGui::GetContentRegionAvail();
        float volumeHeight = showVolume ? 120.0f : 0.0f;
        float chartHeight = avail.y - volumeHeight - 10;
        
        // === MAIN PRICE CHART ===
        if (ImPlot::BeginPlot("##PriceChart", ImVec2(-1, chartHeight),
            ImPlotFlags_NoTitle | ImPlotFlags_NoBoxSelect)) {
            
            int totalCandles = (int)plotter.size();
            int liveCandleIdx = totalCandles;
            
            // Calculate visible range
            double xMin, xMax;
            if (autoScroll) {
                xMax = std::max((double)liveCandleIdx + 0.5, (double)visibleCandles);
                xMin = xMax - visibleCandles;
            } else {
                xMin = scrollOffset;
                xMax = xMin + visibleCandles;
            }
            
            // Ensure we don't scroll past the beginning
            xMin = std::max(xMin, 0.0);
            xMax = std::max(xMax, (double)visibleCandles);
            
            // Setup axes - Use NoAutoFit on X to allow scrolling
            ImPlot::SetupAxis(ImAxis_X1, "Time (Candles)", 
                ImPlotAxisFlags_NoLabel);
            ImPlot::SetupAxis(ImAxis_Y1, "Price", ImPlotAxisFlags_AutoFit);
            
            // Set explicit limits for scrolling
            ImPlot::SetupAxisLimits(ImAxis_X1, xMin, xMax, ImGuiCond_Always);
            
            // Auto-fit Y to visible data
            double yMin = plotter.getPriceMin();
            double yMax = plotter.getPriceMax();
            if (totalCandles > 0) {
                yMin = 999999; yMax = -999999;
                int startIdx = (int)std::max(0.0, xMin);
                int endIdx = (int)std::min((double)liveCandleIdx, xMax);
                for (int i = startIdx; i <= endIdx && i < totalCandles; i++) {
                    const auto& c = plotter.getCandles()[i];
                    yMin = std::min(yMin, c.low);
                    yMax = std::max(yMax, c.high);
                }
                // Include live candle
                if (endIdx >= totalCandles) {
                    auto live = market.getCurrentLiveCandle(candleCounter);
                    yMin = std::min(yMin, live.low);
                    yMax = std::max(yMax, live.high);
                }
                double padding = (yMax - yMin) * 0.1;
                yMin -= padding; yMax += padding;
            }
            ImPlot::SetupAxisLimits(ImAxis_Y1, yMin, yMax, ImGuiCond_Always);
            
            // === LINE PLOT (Real-time) ===
            if (showLinePlot && !priceHistory.empty()) {
                // Convert price history to arrays for plotting
                std::vector<double> xs, ys;
                
                for (const auto& pt : priceHistory) {
                    if (pt.first >= xMin - 1 && pt.first <= xMax + 1) {
                        xs.push_back(pt.first);
                        ys.push_back(pt.second);
                    }
                }
                
                if (xs.size() >= 2) {
                    //ImPlot::SetNextLineStyle(ImVec4(0.0f, 0.9f, 0.4f, 1.0f), 2.0f);
                    ImPlotSpec line_spec;
                    line_spec.LineColor = ImVec4(0.0f, 0.9f, 0.4f, 1.0f);
                    line_spec.LineWeight = 1.5f;
                    ImPlot::PlotLine("Price Line", xs.data(), ys.data(), (int)xs.size(), line_spec);
                }
            }
            
            // === CANDLESTICKS ===
            if (showCandlesticks) {
                Candlestick liveCandle = market.getCurrentLiveCandle(candleCounter);
                plotter.plotCandlesticks(&liveCandle, xMin, xMax);
            }
            
            // === MOVING AVERAGE ===
            if (plotter.size() >= 10 && showLinePlot) {
                std::vector<double> maX, maY;
                int maPeriod = 10;
                int startIdx = std::max((int)std::floor(xMin), maPeriod - 1);
                int endIdx = std::min((int)plotter.size(), (int)std::ceil(xMax));
                
                for (int i = startIdx; i < endIdx; i++) {
                    double sum = 0;
                    for (int j = 0; j < maPeriod; j++) {
                        sum += plotter.getCandles()[i - j].close;
                    }
                    maX.push_back((double)i);
                    maY.push_back(sum / maPeriod);
                }
                if (!maX.empty()) {
                    ImPlotSpec ma10_spec;
                    ma10_spec.LineColor = ImVec4(0.0f, 1.0f, 1.0f, 1.0f);  // Cyan
                    ma10_spec.LineWeight = 1.5f;
                    //ImPlot::SetNextLineStyle(ImVec4(1.0f, 0.8f, 0.0f, 0.8f), 1.5f);
                    ImPlot::PlotLine("MA-10", maX.data(), maY.data(), (int)maX.size(), ma10_spec);
                }
            }
            
            ImPlot::EndPlot();
        }
        
        // === VOLUME CHART ===
        if (showVolume) {
            if (ImPlot::BeginPlot("##VolumeChart", ImVec2(-1, volumeHeight),
                ImPlotFlags_NoTitle | ImPlotFlags_NoBoxSelect | ImPlotFlags_NoLegend)) {
                
                int totalCandles = (int)plotter.size();
                double xMin, xMax;
                if (autoScroll) {
                    xMax = std::max((double)totalCandles + 0.5, (double)visibleCandles);
                    xMin = xMax - visibleCandles;
                } else {
                    xMin = scrollOffset;
                    xMax = xMin + visibleCandles;
                }
                xMin = std::max(xMin, 0.0);
                xMax = std::max(xMax, (double)visibleCandles);
                
                ImPlot::SetupAxis(ImAxis_X1, "Time (Candles)", 
                    ImPlotAxisFlags_NoLabel);
                ImPlot::SetupAxis(ImAxis_Y1, "Volume", ImPlotAxisFlags_AutoFit);
                ImPlot::SetupAxisLimits(ImAxis_X1, xMin, xMax, ImGuiCond_Always);
                
                plotter.plotVolumeBars(xMin, xMax);
                
                ImPlot::EndPlot();
            }
        }
        
        ImGui::End();
    }
    
    void render() {
        // Start ImGui frame
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();
        
        // Docking setup
        //ImGui::DockSpaceOverViewport(ImGui::GetMainViewport());
        
        // Render UI components
        renderControlPanel();
        renderMainChart();
        
        // Display statistics in a separate window
        displayStatistics(plotter.getCandles(), market.getCurrentPrice(), market.getCurrentOpen());
        
        // Render ImGui
        ImGui::Render();
        int display_w, display_h;
        glfwGetFramebufferSize(window, &display_w, &display_h);
        glViewport(0, 0, display_w, display_h);
        glClearColor(0.06f, 0.06f, 0.08f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        
        glfwSwapBuffers(window);
        glfwPollEvents();
    }
    
    void run() {
        auto lastTime = std::chrono::steady_clock::now();
        
        while (!glfwWindowShouldClose(window)) {
            auto currentTime = std::chrono::steady_clock::now();
            double deltaTime = std::chrono::duration<double>(currentTime - lastTime).count();
            lastTime = currentTime;
            
            // Limit delta time to avoid large jumps
            deltaTime = std::min(deltaTime, 0.033);
            
            if (running) {
                updateMarket(deltaTime);
            }
            
            render();
            
            // Handle window close
            if (glfwGetKey(window, GLFW_KEY_ESCAPE) == GLFW_PRESS) {
                glfwSetWindowShouldClose(window, true);
            }
        }
    }
};

int main() {
    try {
        CandlestickApp app;
        app.run();
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "Error: " << e.what() << std::endl;
        return 1;
    }
}

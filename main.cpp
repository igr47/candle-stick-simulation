#include "imgui.h"
#include "imgui_impl_glfw.h"
#include "imgui_impl_opengl3.h"
#include "implot.h"
#include "implot_internal.h"
#include <GLFW/glfw3.h>
#include <iostream>
#include <vector>
#include <random>
#include <chrono>
#include <thread>
#include <cmath>
#include <deque>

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
    CandlestickPlotter(int maxCandlesToKeep = 100) : maxCandles(maxCandlesToKeep) {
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
        double padding = (priceMax - priceMin) * 0.1;
        priceMin -= padding;
        priceMax += padding;
    }
    
    void plotCandlesticks() {
        if (candles.empty()) return;
        
        ImDrawList* drawList = ImPlot::GetPlotDrawList();
        ImVec2 plotPos = ImPlot::GetPlotPos();
        ImVec2 plotSize = ImPlot::GetPlotSize();
        
        // Get the plot limits
        ImPlotRect limits = ImPlot::GetPlotLimits();
        
        // Calculate candle width
        double xMin = limits.X.Min;
        double xMax = limits.X.Max;
        double candleWidth = (xMax - xMin) / maxCandles * 0.7;
        float candleWidthPx = 6.0f; 
        
        // Plot each candlestick
        for (size_t i = 0; i < candles.size(); i++) {
            const auto& candle = candles[i];
            //double x = candle.timeIndex + i;
            double x = (double)i;
            
            // Convert data coordinates to pixel coordinates
            ImVec2 highPixel = ImPlot::PlotToPixels(ImVec2(x, candle.high));
            ImVec2 lowPixel = ImPlot::PlotToPixels(ImVec2(x, candle.low));
            ImVec2 bodyTopPixel = ImPlot::PlotToPixels(ImVec2(x, candle.getBodyHigh()));
            ImVec2 bodyBottomPixel = ImPlot::PlotToPixels(ImVec2(x, candle.getBodyLow()));
            
            // Calculate body rectangle
            //float bodyLeft = highPixel.x - candleWidth / 2;
            //float bodyRight = highPixel.x + candleWidth / 2;
            float bodyLeft  = highPixel.x - candleWidthPx * 0.5f;
            float bodyRight = highPixel.x + candleWidthPx * 0.5f;
            
            // Set color based on bullish/bearish
            ImU32 color;
            if (candle.isBullish()) {
                color = IM_COL32(0, 255, 0, 255); // Green for bullish
            } else {
                color = IM_COL32(255, 0, 0, 255); // Red for bearish
            }
            
            // Draw the wick (line from high to low)
            drawList->AddLine(ImVec2(highPixel.x, highPixel.y), 
                            ImVec2(lowPixel.x, lowPixel.y), 
                            color, 1.0f);
            
            // Draw the body (filled rectangle)
            if (candle.isBullish()) {
                // Bullish: fill from open to close
                drawList->AddRectFilled(ImVec2(bodyLeft, bodyBottomPixel.y),
                                      ImVec2(bodyRight, bodyTopPixel.y),
                                      color);
            } else {
                // Bearish: fill from close to open
                drawList->AddRectFilled(ImVec2(bodyLeft, bodyTopPixel.y),
                                      ImVec2(bodyRight, bodyBottomPixel.y),
                                      color);
            }
            
            // Draw body outline
            drawList->AddRect(ImVec2(bodyLeft, bodyTopPixel.y),
                            ImVec2(bodyRight, bodyBottomPixel.y),
                            IM_COL32(255, 255, 255, 255), 0.0f, 0, 1.0f);
        }
    }
    
    void plotVolumeBars() {
        if (candles.empty()) return;
        
        // Switch to volume y-axis (assuming we have a secondary y-axis)
        if (ImPlot::BeginAlignedPlots("##Volume", ImAxis_Y2)) {
            ImPlot::SetNextAxesLimits(0, candles.size(), 0, 50000);
            
            if (ImPlot::BeginPlot("Volume", ImVec2(-1, 150))) {
                ImPlot::SetupAxis(ImAxis_X1, "Time");
                ImPlot::SetupAxis(ImAxis_Y1, "Volume");

                for (size_t i = 0; i < candles.size(); i++) {
                    const auto& candle = candles[i];
                    double x = candle.timeIndex + i;
                    
                    ImU32 color = candle.isBullish() ? 
                        IM_COL32(0, 100, 0, 200) : IM_COL32(100, 0, 0, 200);
                    
                    ImPlot::PlotBars("Volume", &x, &candle.volume, 1, 0.8);
                }
                ImPlot::EndPlot();
            }
        }
    }
    
    const std::deque<Candlestick>& getCandles() const { return candles; }
    double getPriceMin() const { return priceMin; }
    double getPriceMax() const { return priceMax; }
};

// Helper function to display candlestick statistics
void displayStatistics(const std::deque<Candlestick>& candles) {
    if (candles.empty()) return;
    
    ImGui::Begin("Market Statistics");
    
    const auto& latest = candles.back();
    
    ImGui::Text("Current Market State:");
    ImGui::Separator();
    ImGui::Text("Open:  $%.2f", latest.open);
    ImGui::Text("High:  $%.2f", latest.high);
    ImGui::Text("Low:   $%.2f", latest.low);
    ImGui::Text("Close: $%.2f", latest.close);
    ImGui::Text("Volume: %.0f", latest.volume);
    
    // Calculate percentage change
    double change = ((latest.close - latest.open) / latest.open) * 100.0;
    ImGui::Text("Change: %.2f%%", change);
    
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
    
public:
    CandlestickApp() : running(true), lastUpdateTime(0), candleStartTime(0), candleCounter(0) {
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
        
        window = glfwCreateWindow(1280, 720, "Candlestick Market Simulator", NULL, NULL);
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
        
        // Set ImGui style
        ImGui::StyleColorsDark();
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
        
        // Check if current candle is complete (5 seconds per candle)
        if (market.isCandleComplete(5.0)) {
            // Complete the current candle
            Candlestick newCandle = market.completeCurrentCandle();
            newCandle.timeIndex = candleCounter++;
            plotter.addCandle(newCandle);
            
            // Start a new candle
            market.startNewCandle();
        }
    }
    
    void render() {
        // Start ImGui frame
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();
        
        // Create main window
        ImGui::Begin("Candlestick Market Simulator", nullptr, ImGuiWindowFlags_NoCollapse);
        
        // Display current price in title bar
        ImGui::Text("Current Price: $%.2f", market.getCurrentPrice());
        ImGui::Text("Candles Generated: %d", plotter.getCandles().size());
        ImGui::SameLine();
        
        // Control buttons
        if (ImGui::Button(running ? "Pause" : "Resume")) {
            running = !running;
        }
        ImGui::SameLine();
        if (ImGui::Button("Reset")) {
            // Reset simulation
            plotter = CandlestickPlotter(100);
            market = MarketSimulator();
            candleCounter = 0;
        }
        
        ImGui::Separator();
        
        // Create plot for candlesticks
        ImVec2 plotSize = ImGui::GetContentRegionAvail();
        plotSize.y -= 200; // Reserve space for volume plot
        
        if (ImPlot::BeginPlot("##CandlestickChart", plotSize)) {
            // Setup axes
            //ImPlot::SetupAxis(ImAxis_X1, "Time (Candles)", ImPlotAxisFlags_AutoFit);
            //ImPlot::SetupAxis(ImAxis_Y1, "Price ($)", ImPlotAxisFlags_AutoFit);
            ImPlot::SetupAxisLimits(ImAxis_X1, 0, plotter.getCandles().size(), ImGuiCond_Always);
            ImPlot::SetupAxisLimits(ImAxis_Y1, plotter.getPriceMin(), plotter.getPriceMax(), ImGuiCond_Always);
            ImPlot::SetupAxisLimits(ImAxis_X1, 0, 100);
            ImPlot::SetupAxisLimits(ImAxis_Y1, 80, 120);
            
            // Set axis flags for better visualization
            // Plot the candlesticks
            plotter.plotCandlesticks();
            
            // Optionally plot a moving average line
            if (plotter.getCandles().size() > 5) {
                std::vector<double> maValues;
                std::vector<double> xValues;
                int maPeriod = std::min(10, (int)plotter.getCandles().size());
                
                for (size_t i = maPeriod - 1; i < plotter.getCandles().size(); i++) {
                    double sum = 0;
                    for (int j = 0; j < maPeriod; j++) {
                        sum += plotter.getCandles()[i - j].close;
                    }
                    maValues.push_back(sum / maPeriod);
                    xValues.push_back(i);
                }
                
                //ImPlot::SetNextLineStyle(ImVec4(1, 1, 0, 1), 1.5f);
                ImPlotSpec ma_spec;
                ma_spec.LineColor = ImVec4(1, 1, 0, 1);  // Yellow
                ma_spec.LineWeight = 1.5f;
                ImPlot::PlotLine("MA-10", xValues.data(), maValues.data(), maValues.size(),ma_spec);
            }
            
            ImPlot::EndPlot();
        }
        
        // Volume subplot
        if (ImPlot::BeginPlot("##VolumeChart", ImVec2(-1, 150))) {
            ImPlot::SetupAxis(ImAxis_X1, "Time (Candle)");
            ImPlot::SetupAxis(ImAxis_Y1, "Volume");
            
            // Plot volume bars
            const auto& candles = plotter.getCandles();
            for (size_t i = 0; i < candles.size(); i++) {
                double x = i;
                ImU32 color = candles[i].isBullish() ? 
                    IM_COL32(0, 200, 0, 150) : IM_COL32(200, 0, 0, 150);
                
                // Simplified volume plot using ImPlot API
                std::vector<double> xs = {x};
                std::vector<double> vols = {candles[i].volume};
                ImPlot::PlotBars("Volume", xs.data(), vols.data(), xs.size(), 0.8);
            }
            
            ImPlot::EndPlot();
        }
        
        ImGui::End();
        
        // Display statistics in a separate window
        displayStatistics(plotter.getCandles());
        
        // Render ImGui
        ImGui::Render();
        int display_w, display_h;
        glfwGetFramebufferSize(window, &display_w, &display_h);
        glViewport(0, 0, display_w, display_h);
        glClearColor(0.1f, 0.1f, 0.1f, 1.0f);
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

#include "imgui.h"
#include "imgui_impl_glfw.h"
#include "imgui_impl_opengl3.h"
#include "implot.h"
#include <GLFW/glfw3.h>
#include <iostream>
#include <vector>
#include <random>
#include <chrono>
#include <cmath>
#include <deque>
#include <algorithm>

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
    
    void updateMarket(double timeStepSeconds = 0.016) {
        double priceChange = trend * timeStepSeconds * 2.0;
        priceChange += moveDist(rng) * volatility * std::sqrt(timeStepSeconds);
        
        if (noiseDist(rng) > 0.95) {
            volatility = std::min(volatility + 0.5, 3.0);
            priceChange += moveDist(rng) * 2.0;
        } else {
            volatility = volatility * 0.995 + 0.5 * 0.005;
        }
        
        currentPrice += priceChange;
        currentPrice = std::max(currentPrice, 0.01);
        trend = trend * 0.99 + priceChange * 0.01;
        
        currentHigh = std::max(currentHigh, currentPrice);
        currentLow = std::min(currentLow, currentPrice);
        currentVolume += std::abs(priceChange) * 1000 + 100;
    }
    
    bool isCandleComplete(double candleDurationSeconds = 5.0) {
        if (!candleActive) return false;
        
        auto now = std::chrono::steady_clock::now();
        double elapsed = std::chrono::duration<double>(now - candleStartTime).count();
        
        return elapsed >= candleDurationSeconds;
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
};

// Custom candlestick plotter for ImPlot
class CandlestickPlotter {
private:
    std::deque<Candlestick> candles;
    int maxCandles;
    
public:
    CandlestickPlotter(int maxCandlesToKeep = 100) : maxCandles(maxCandlesToKeep) {}
    
    void addCandle(const Candlestick& candle) {
        candles.push_back(candle);
        
        while ((int)candles.size() > maxCandles) {
            candles.pop_front();
        }
    }
    
    void plotCandlesticks() {
        if (candles.empty()) return;
        
        ImDrawList* drawList = ImPlot::GetPlotDrawList();
        ImPlotRect limits = ImPlot::GetPlotLimits();
        
        double xMin = limits.X.Min;
        double xMax = limits.X.Max;
        double candleWidth = (xMax - xMin) / maxCandles * 0.7;
        
        for (size_t i = 0; i < candles.size(); i++) {
            const auto& candle = candles[i];
            double x = i; // Use index as x-coordinate
            
            ImVec2 highPixel = ImPlot::PlotToPixels(ImVec2(x, candle.high));
            ImVec2 lowPixel = ImPlot::PlotToPixels(ImVec2(x, candle.low));
            ImVec2 bodyTopPixel = ImPlot::PlotToPixels(ImVec2(x, candle.getBodyHigh()));
            ImVec2 bodyBottomPixel = ImPlot::PlotToPixels(ImVec2(x, candle.getBodyLow()));
            
            float bodyLeft = highPixel.x - candleWidth / 2;
            float bodyRight = highPixel.x + candleWidth / 2;
            
            ImU32 color = candle.isBullish() ? IM_COL32(0, 255, 0, 255) : IM_COL32(255, 0, 0, 255);
            
            // Draw wick
            drawList->AddLine(ImVec2(highPixel.x, highPixel.y), 
                            ImVec2(lowPixel.x, lowPixel.y), 
                            color, 1.0f);
            
            // Draw body
            if (candle.isBullish()) {
                drawList->AddRectFilled(ImVec2(bodyLeft, bodyBottomPixel.y),
                                      ImVec2(bodyRight, bodyTopPixel.y),
                                      color);
            } else {
                drawList->AddRectFilled(ImVec2(bodyLeft, bodyTopPixel.y),
                                      ImVec2(bodyRight, bodyBottomPixel.y),
                                      color);
            }
            
            // Draw outline
            drawList->AddRect(ImVec2(bodyLeft, bodyTopPixel.y),
                            ImVec2(bodyRight, bodyBottomPixel.y),
                            IM_COL32(255, 255, 255, 255), 0.0f, 0, 1.0f);
        }
    }
    
    void plotMovingAverage() {
        if (candles.size() < 10) return;
        
        std::vector<double> maValues;
        std::vector<double> xValues;
        int maPeriod = 10;
        
        for (size_t i = maPeriod - 1; i < candles.size(); i++) {
            double sum = 0;
            for (int j = 0; j < maPeriod; j++) {
                sum += candles[i - j].close;
            }
            maValues.push_back(sum / maPeriod);
            xValues.push_back(i);
        }
        
        // Plot moving average line
        ImPlot::PlotLine("MA-10", xValues.data(), maValues.data(), maValues.size());
    }
    
    const std::deque<Candlestick>& getCandles() const { return candles; }
    void clear() { candles.clear(); }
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
    
    double change = ((latest.close - latest.open) / latest.open) * 100.0;
    ImGui::Text("Change: %.2f%%", change);
    
    ImGui::Separator();
    ImGui::Text("Candle Analysis:");
    ImGui::Text("Type: %s", latest.isBullish() ? "Bullish (Green)" : "Bearish (Red)");
    
    if (latest.getTotalRange() > 0) {
        ImGui::Text("Body/Wick Ratio: %.2f", latest.getBodyLength() / latest.getTotalRange());
    }
    
    if (candles.size() > 1) {
        double totalChange = ((candles.back().close - candles.front().open) / candles.front().open) * 100.0;
        ImGui::Text("Total Change (last %zu candles): %.2f%%", candles.size(), totalChange);
    }
    
    double avgRange = 0;
    for (const auto& candle : candles) {
        avgRange += candle.getTotalRange();
    }
    avgRange /= candles.size();
    ImGui::Text("Avg. Range: $%.2f", avgRange);
    
    // Add some color coding for the latest candle
    ImGui::Separator();
    ImGui::Text("Signal:");
    if (latest.isBullish()) {
        ImGui::TextColored(ImVec4(0, 1, 0, 1), "Bullish Sentiment");
    } else {
        ImGui::TextColored(ImVec4(1, 0, 0, 1), "Bearish Sentiment");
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
    int candleCounter;
    float candleDuration;
    
public:
    CandlestickApp() : running(true), candleCounter(0), candleDuration(5.0f) {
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
        
        glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
        glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
        glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
        
        window = glfwCreateWindow(1280, 720, "Candlestick Market Simulator", NULL, NULL);
        if (!window) {
            glfwTerminate();
            throw std::runtime_error("Failed to create window");
        }
        
        glfwMakeContextCurrent(window);
        glfwSwapInterval(1);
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
        
        ImGui::StyleColorsDark();
        
        // ImPlot style
        //ImPlot::GetStyle().Colors[ImPlotCol_Line] = IM_COL32(255, 255, 0, 255);
        ImPlot::GetStyle().Colors[ImPlotCol_PlotBorder] = ImVec4(1.0f, 1.0f, 0.0f, 1.0f); // Yellow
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
        
        if (market.isCandleComplete(candleDuration)) {
            Candlestick newCandle = market.completeCurrentCandle();
            newCandle.timeIndex = candleCounter++;
            plotter.addCandle(newCandle);
            market.startNewCandle();
        }
    }
    
    void render() {
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();
        
        // Main window
        ImGui::Begin("Candlestick Market Simulator", nullptr, ImGuiWindowFlags_NoCollapse);
        
        // Control panel
        ImGui::Text("Current Price: $%.2f", market.getCurrentPrice());
        ImGui::Text("Candles Generated: %zu", plotter.getCandles().size());
        ImGui::SameLine();
        
        if (ImGui::Button(running ? "Pause" : "Resume")) {
            running = !running;
        }
        ImGui::SameLine();
        if (ImGui::Button("Reset")) {
            plotter.clear();
            market = MarketSimulator();
            candleCounter = 0;
        }
        
        // Candle duration slider
        ImGui::SameLine();
        ImGui::SetNextItemWidth(150);
        ImGui::SliderFloat("Candle Duration", &candleDuration, 1.0f, 10.0f, "%.1f sec");
        
        ImGui::Separator();
        
        // Candlestick chart
        ImVec2 plotSize = ImGui::GetContentRegionAvail();
        plotSize.y -= 200;
        
        if (ImPlot::BeginPlot("##CandlestickChart", plotSize)) {
            ImPlot::SetupAxis(ImAxis_X1, "Candle Number");
            ImPlot::SetupAxis(ImAxis_Y1, "Price ($)");
            
            // Set axis flags
            ImPlot::SetupAxis(ImAxis_X1, nullptr, ImPlotAxisFlags_AutoFit);
            ImPlot::SetupAxis(ImAxis_Y1, nullptr, ImPlotAxisFlags_AutoFit);
            
            // Plot candlesticks
            plotter.plotCandlesticks();
            
            // Plot moving average
            plotter.plotMovingAverage();
            
            ImPlot::EndPlot();
        }
        
        // Volume chart
        if (ImPlot::BeginPlot("##VolumeChart", ImVec2(-1, 150))) {
            ImPlot::SetupAxis(ImAxis_X1, "Candle Number");
            ImPlot::SetupAxis(ImAxis_Y1, "Volume");
            
            const auto& candles = plotter.getCandles();
            if (!candles.empty()) {
                std::vector<double> volumes;
                std::vector<double> indices;
                
                for (size_t i = 0; i < candles.size(); i++) {
                    volumes.push_back(candles[i].volume);
                    indices.push_back(i);
                }
                
                ImPlot::PlotBars("Volume", indices.data(), volumes.data(), volumes.size(), 0.8);
            }
            
            ImPlot::EndPlot();
        }
        
        ImGui::End();
        
        // Statistics window
        displayStatistics(plotter.getCandles());
        
        // Help window
        ImGui::Begin("Help");
        ImGui::Text("Controls:");
        ImGui::BulletText("Pause/Resume - Freeze/Unfreeze simulation");
        ImGui::BulletText("Reset - Start over");
        ImGui::BulletText("Candle Duration - Change how fast candles form");
        ImGui::BulletText("ESC - Exit application");
        ImGui::Separator();
        ImGui::Text("Candlestick Colors:");
        ImGui::TextColored(ImVec4(0, 1, 0, 1), "Green (Bullish) - Price went up");
        ImGui::TextColored(ImVec4(1, 0, 0, 1), "Red (Bearish) - Price went down");
        ImGui::Text("Yellow Line - 10-period Moving Average");
        ImGui::End();
        
        // Render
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
            deltaTime = std::min(deltaTime, 0.033);
            
            if (running) {
                updateMarket(deltaTime);
            }
            
            render();
            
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

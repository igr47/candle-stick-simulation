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
#include <iomanip>
#include <unordered_map>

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

// Thread-safe market data container
class MarketData {
private:
    mutable std::shared_mutex mutex;
    std::deque<Candlestick> candles;
    std::deque<std::pair<double, double>> priceHistory;
    double currentPrice;
    double currentOpen;
    double currentHigh;
    double currentLow;
    double currentVolume;
    int candleCounter;
    double priceMin;
    double priceMax;
    size_t maxCandles;
    
public:
    MarketData(size_t maxCandlesToKeep = 200) 
        : currentPrice(100.0), currentOpen(100.0), currentHigh(100.0), 
          currentLow(100.0), currentVolume(0.0), candleCounter(0),
          priceMin(90.0), priceMax(110.0), maxCandles(maxCandlesToKeep) {}
    
    void updatePrice(double price) {
        std::unique_lock<std::shared_mutex> lock(mutex);
        currentPrice = price;
        currentHigh = std::max(currentHigh, price);
        currentLow = std::min(currentLow, price);
    }
    
    void addCandle(const Candlestick& candle) {
        std::unique_lock<std::shared_mutex> lock(mutex);
        candles.push_back(candle);
        while (candles.size() > maxCandles) {
            candles.pop_front();
        }
        candleCounter++;
        updatePriceRange();
    }
    
    void startNewCandle() {
        std::unique_lock<std::shared_mutex> lock(mutex);
        currentOpen = currentPrice;
        currentHigh = currentPrice;
        currentLow = currentPrice;
        currentVolume = 0;
    }
    
    void addPricePoint(double candleIndex, double price) {
        std::unique_lock<std::shared_mutex> lock(mutex);
        priceHistory.push_back({candleIndex, price});
        while (priceHistory.size() > 2000) {
            priceHistory.pop_front();
        }
    }
    
    std::deque<Candlestick> getCandles() const {
        std::shared_lock<std::shared_mutex> lock(mutex);
        return candles;
    }
    
    std::deque<std::pair<double, double>> getPriceHistory() const {
        std::shared_lock<std::shared_mutex> lock(mutex);
        return priceHistory;
    }
    
    Candlestick getLiveCandle() const {
        std::shared_lock<std::shared_mutex> lock(mutex);
        return Candlestick(currentOpen, currentHigh, currentLow, currentPrice, 
                          currentVolume, candleCounter);
    }
    
    double getCurrentPrice() const {
        std::shared_lock<std::shared_mutex> lock(mutex);
        return currentPrice;
    }
    
    double getCurrentOpen() const {
        std::shared_lock<std::shared_mutex> lock(mutex);
        return currentOpen;
    }
    
    int getCandleCounter() const {
        std::shared_lock<std::shared_mutex> lock(mutex);
        return candleCounter;
    }
    
    size_t getCandleCount() const {
        std::shared_lock<std::shared_mutex> lock(mutex);
        return candles.size();
    }
    
    double getPriceMin() const {
        std::shared_lock<std::shared_mutex> lock(mutex);
        return priceMin;
    }
    
    double getPriceMax() const {
        std::shared_lock<std::shared_mutex> lock(mutex);
        return priceMax;
    }
    
private:
    void updatePriceRange() {
        if (candles.empty()) return;
        priceMin = candles[0].low;
        priceMax = candles[0].high;
        for (const auto& candle : candles) {
            priceMin = std::min(priceMin, candle.low);
            priceMax = std::max(priceMax, candle.high);
        }
        double padding = (priceMax - priceMin) * 0.15;
        priceMin -= padding;
        priceMax += padding;
    }
};

// Market simulator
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
    
    bool isCandleComplete(double candleDurationSeconds = 2.0) {
        if (!candleActive) return false;
        auto now = std::chrono::steady_clock::now();
        double elapsed = std::chrono::duration<double>(now - candleStartTime).count();
        return elapsed >= candleDurationSeconds;
    }
    
    Candlestick completeCurrentCandle(int candleCounter) {
        Candlestick candle(currentOpen, currentHigh, currentLow, currentPrice, 
                          currentVolume, candleCounter);
        candleActive = false;
        return candle;
    }
    
    double getCurrentPrice() const { return currentPrice; }
};

// Terminal display thread function
void terminalDisplayThread(std::shared_ptr<MarketData> data, 
                          std::atomic<bool>& running,
                          std::atomic<bool>& terminalActive) {
    std::cout << "Terminal display started.\n";
    
    while (running && terminalActive) {
        #ifdef _WIN32
            system("cls");
        #else
            system("clear");
        #endif
        
        double price = data->getCurrentPrice();
        double open = data->getCurrentOpen();
        double change = ((price - open) / open) * 100.0;
        auto candles = data->getCandles();
        
        std::cout << "=== Market Simulation Terminal Display ===\n";
        std::cout << "----------------------------------------\n";
        std::cout << "Current Price: $" << std::fixed << std::setprecision(2) << price;
        std::cout << " (" << (change >= 0 ? "+" : "") << change << "%)\n";
        std::cout << "Open Price:    $" << open << "\n";
        
        if (!candles.empty()) {
            const auto& latest = candles.back();
            std::cout << "----------------------------------------\n";
            std::cout << "Latest Candle:\n";
            std::cout << "  High:  $" << latest.high << "\n";
            std::cout << "  Low:   $" << latest.low << "\n";
            std::cout << "  Close: $" << latest.close << "\n";
            std::cout << "  Volume: " << latest.volume << "\n";
            std::cout << "  Type: " << (latest.isBullish() ? "Bullish" : "Bearish") << "\n";
            
            if (candles.size() >= 10) {
                double ma10 = 0;
                for (size_t i = candles.size() - 10; i < candles.size(); i++) {
                    ma10 += candles[i].close;
                }
                ma10 /= 10;
                std::cout << "----------------------------------------\n";
                std::cout << "MA-10: $" << ma10 << "\n";
                std::cout << "Total Candles: " << candles.size() << "\n";
            }
        }
        
        std::cout << "----------------------------------------\n";
        std::cout << "Updates every 1 second.\n";
        
        std::this_thread::sleep_for(std::chrono::seconds(1));
    }
    std::cout << "Terminal display stopped.\n";
}

// Custom candlestick plotter
class CandlestickPlotter {
public:
    void plotCandlesticks(const std::deque<Candlestick>& candles,
                         const Candlestick* liveCandle,
                         double xMin, double xMax) {
        if (candles.empty() && !liveCandle) return;
        
        ImDrawList* drawList = ImPlot::GetPlotDrawList();
        
        size_t startIdx = 0;
        size_t endIdx = candles.size();
        
        if (xMin >= 0 && xMax >= 0) {
            startIdx = std::max((size_t)0, (size_t)std::floor(xMin));
            endIdx = std::min(candles.size(), (size_t)std::ceil(xMax) + 1);
        }
        
        float candleWidthPx = 8.0f;
        
        for (size_t i = startIdx; i < endIdx; i++) {
            if (i >= candles.size()) break;
            const auto& candle = candles[i];
            double x = (double)i;
            
            ImVec2 highPixel = ImPlot::PlotToPixels(ImVec2(x, candle.high));
            ImVec2 lowPixel = ImPlot::PlotToPixels(ImVec2(x, candle.low));
            ImVec2 bodyTopPixel = ImPlot::PlotToPixels(ImVec2(x, candle.getBodyHigh()));
            ImVec2 bodyBottomPixel = ImPlot::PlotToPixels(ImVec2(x, candle.getBodyLow()));
            
            float bodyLeft  = highPixel.x - candleWidthPx * 0.5f;
            float bodyRight = highPixel.x + candleWidthPx * 0.5f;
            
            ImU32 color = candle.isBullish() ? 
                IM_COL32(0, 230, 118, 255) : IM_COL32(255, 82, 82, 255);
            
            drawList->AddLine(ImVec2(highPixel.x, highPixel.y), 
                            ImVec2(lowPixel.x, lowPixel.y), color, 1.5f);
            
            float topY = std::min(bodyTopPixel.y, bodyBottomPixel.y);
            float botY = std::max(bodyTopPixel.y, bodyBottomPixel.y);
            if (std::abs(botY - topY) < 1.0f) botY = topY + 1.0f;
            
            drawList->AddRectFilled(ImVec2(bodyLeft, topY),
                                  ImVec2(bodyRight, botY), color);
            drawList->AddRect(ImVec2(bodyLeft, topY),
                            ImVec2(bodyRight, botY),
                            IM_COL32(255, 255, 255, 100), 0.0f, 0, 1.0f);
        }

        if (liveCandle != nullptr) {
            size_t i = candles.size();
            const auto& candle = *liveCandle;
            double x = (double)i;
            
            ImVec2 highPixel = ImPlot::PlotToPixels(ImVec2(x, candle.high));
            ImVec2 lowPixel = ImPlot::PlotToPixels(ImVec2(x, candle.low));
            ImVec2 openPixel = ImPlot::PlotToPixels(ImVec2(x, candle.open));
            ImVec2 closePixel = ImPlot::PlotToPixels(ImVec2(x, candle.close));
            
            float bodyLeft  = highPixel.x - candleWidthPx * 0.5f;
            float bodyRight = highPixel.x + candleWidthPx * 0.5f;
            
            ImU32 color = candle.isBullish() ? 
                IM_COL32(0, 230, 118, 180) : IM_COL32(255, 82, 82, 180);
            
            drawList->AddLine(ImVec2(highPixel.x, highPixel.y),
                            ImVec2(highPixel.x, lowPixel.y), color, 1.5f);
            
            float top = std::min(openPixel.y, closePixel.y);
            float bottom = std::max(openPixel.y, closePixel.y);
            if (fabs(top - bottom) < 1.0f) bottom = top + 1.0f;
            
            drawList->AddRectFilled(ImVec2(bodyLeft, top),
                                  ImVec2(bodyRight, bottom), color);
            drawList->AddRect(ImVec2(bodyLeft, top),
                            ImVec2(bodyRight, bottom),
                            IM_COL32(255, 255, 255, 200), 0.0f, 0, 1.5f);
        }
    }
};

// Registry mapping each GLFW window to its own ImGui context.
// Needed because ImGui_ImplGlfw's input callbacks don't know which
// window they belong to -- they operate on "whatever ImGui context is
// currently current". With two windows sharing the process, the render
// loop leaves a different context "current" than the one that should
// handle an incoming input event, corrupting/segfaulting things.
// The wrapper callbacks below fix that by looking up and switching to
// the correct context for the specific window the event came from,
// before forwarding to the real ImGui_ImplGlfw callback.
static std::unordered_map<GLFWwindow*, ImGuiContext*> g_windowContextMap;

// Individual window renderer for each GLFW window
class WindowRenderer {
private:
    GLFWwindow* window;
    ImGuiContext* imguiContext;
    ImPlotContext* implotContext;
    std::shared_ptr<MarketData> data;
    CandlestickPlotter plotter;
    bool isVisible;
    std::string windowTitle;
    int visibleCandles;
    double scrollOffset;
    bool autoScroll;

    bool showControls;
    
public:
    WindowRenderer(GLFWwindow* win, const std::string& title, 
                  std::shared_ptr<MarketData> marketData)
        : window(win), data(marketData), isVisible(true), windowTitle(title),
          visibleCandles(50), scrollOffset(0), autoScroll(true), showControls(true) {
        
        // CRITICAL: Make this window's OpenGL context current before creating ImGui context
        glfwMakeContextCurrent(window);
        
        // Create separate ImGui context for this window
        imguiContext = ImGui::CreateContext();
        ImGui::SetCurrentContext(imguiContext);
        
        // Create separate ImPlot context
        implotContext = ImPlot::CreateContext();
        ImPlot::SetCurrentContext(implotContext);
        
        // Setup ImGui for this window
        ImGuiIO& io = ImGui::GetIO();
        io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
        
        // Register this window -> context mapping BEFORE installing any
        // callbacks, so the wrappers below can resolve it correctly.
        g_windowContextMap[window] = imguiContext;
        
        // Initialize backend WITHOUT letting it auto-install GLFW callbacks
        // (the "false" here). Auto-installed callbacks don't know which
        // window they came from and would operate on whatever ImGui context
        // happens to be "current" at the time -- wrong when two windows are
        // both alive. We install our own routing callbacks instead.
        ImGui_ImplGlfw_InitForOpenGL(window, false);
        installRoutedCallbacks();
        
        ImGui_ImplOpenGL3_Init("#version 330");
        
        // Setup style
        ImGui::StyleColorsDark();
        ImGuiStyle& style = ImGui::GetStyle();
        style.WindowRounding = 4.0f;
        style.FrameRounding = 4.0f;
        style.GrabRounding = 4.0f;
        
        ImVec4* colors = style.Colors;
        colors[ImGuiCol_WindowBg] = ImVec4(0.08f, 0.08f, 0.10f, 1.0f);
        colors[ImGuiCol_FrameBg] = ImVec4(0.15f, 0.15f, 0.18f, 1.0f);
    }
    
    ~WindowRenderer() {
        if (imguiContext) {
            ImGui::SetCurrentContext(imguiContext);
            ImPlot::SetCurrentContext(implotContext);
            ImGui_ImplOpenGL3_Shutdown();
            ImGui_ImplGlfw_Shutdown();
            ImPlot::DestroyContext(implotContext);
            ImGui::DestroyContext(imguiContext);
        }
        // Remove this window from the routing registry so no stale
        // callback can ever dereference a destroyed context again.
        g_windowContextMap.erase(window);
    }
    
private:
    // Installs callbacks that select the correct ImGui context for THIS
    // window before forwarding to the real ImGui_ImplGlfw handler. This is
    // what allows two independent windows/contexts to receive input safely
    // at the same time.
    void installRoutedCallbacks() {
        glfwSetWindowFocusCallback(window, WindowRenderer::RoutedFocusCallback);
        glfwSetCursorEnterCallback(window, WindowRenderer::RoutedCursorEnterCallback);
        glfwSetCursorPosCallback(window, WindowRenderer::RoutedCursorPosCallback);
        glfwSetMouseButtonCallback(window, WindowRenderer::RoutedMouseButtonCallback);
        glfwSetScrollCallback(window, WindowRenderer::RoutedScrollCallback);
        glfwSetKeyCallback(window, WindowRenderer::RoutedKeyCallback);
        glfwSetCharCallback(window, WindowRenderer::RoutedCharCallback);
    }
    
    static void SelectContextFor(GLFWwindow* win) {
        auto it = g_windowContextMap.find(win);
        if (it != g_windowContextMap.end()) {
            ImGui::SetCurrentContext(it->second);
        }
    }
    
    static void RoutedFocusCallback(GLFWwindow* win, int focused) {
        SelectContextFor(win);
        ImGui_ImplGlfw_WindowFocusCallback(win, focused);
    }
    static void RoutedCursorEnterCallback(GLFWwindow* win, int entered) {
        SelectContextFor(win);
        ImGui_ImplGlfw_CursorEnterCallback(win, entered);
    }
    static void RoutedCursorPosCallback(GLFWwindow* win, double x, double y) {
        SelectContextFor(win);
        ImGui_ImplGlfw_CursorPosCallback(win, x, y);
    }
    static void RoutedMouseButtonCallback(GLFWwindow* win, int button, int action, int mods) {
        SelectContextFor(win);
        ImGui_ImplGlfw_MouseButtonCallback(win, button, action, mods);
    }
    static void RoutedScrollCallback(GLFWwindow* win, double xoffset, double yoffset) {
        SelectContextFor(win);
        ImGui_ImplGlfw_ScrollCallback(win, xoffset, yoffset);
    }
    static void RoutedKeyCallback(GLFWwindow* win, int key, int scancode, int action, int mods) {
        SelectContextFor(win);
        ImGui_ImplGlfw_KeyCallback(win, key, scancode, action, mods);
    }
    static void RoutedCharCallback(GLFWwindow* win, unsigned int c) {
        SelectContextFor(win);
        ImGui_ImplGlfw_CharCallback(win, c);
    }
    
public:
    
    void render() {
        if (!isVisible) return;
        
        //  Set the correct context for this window
        glfwMakeContextCurrent(window);
        ImGui::SetCurrentContext(imguiContext);
        ImPlot::SetCurrentContext(implotContext);
        
        // Start ImGui frame
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();
        
        // Render content based on window type
        if (windowTitle == "Candlestick Chart") {
            renderControls();
            renderCandlestickChart();
        } else if (windowTitle == "Line Plot") {
            renderLinePlotControls();
            renderLinePlotChart();
        }
        
        // Render
        ImGui::Render();
        int display_w, display_h;
        glfwGetFramebufferSize(window, &display_w, &display_h);
        glViewport(0, 0, display_w, display_h);
        glClearColor(0.06f, 0.06f, 0.08f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        
        glfwSwapBuffers(window);
    }
    
    void renderControls() {
        ImGui::Begin("Controls", &showControls, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_AlwaysAutoResize);
        
        double currentPrice = data->getCurrentPrice();
        double openPrice = data->getCurrentOpen();
        double change = ((currentPrice - openPrice) / openPrice) * 100.0;
        
        ImGui::Text("Price: ");
        ImGui::SameLine();
        if (change >= 0) {
            ImGui::TextColored(ImVec4(0.0f, 0.9f, 0.4f, 1.0f), "$%.2f (+%.2f%%)", 
                              currentPrice, change);
        } else {
            ImGui::TextColored(ImVec4(0.9f, 0.2f, 0.2f, 1.0f), "$%.2f (%.2f%%)", 
                              currentPrice, change);
        }
        
        ImGui::Separator();
        ImGui::Checkbox("Auto-Scroll", &autoScroll);
        ImGui::SliderInt("Visible Candles", &visibleCandles, 10, 150);
        
        ImGui::Separator();
        ImGui::Text("Candles: %zu", data->getCandleCount());
        
        if (ImGui::Button("Close This Window", ImVec2(200, 30))) {
            isVisible = false;
            glfwHideWindow(window);
        }
        
        ImGui::End();
    }

    void renderLinePlotControls() {
        ImGui::Begin("Controls", &showControls, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_AlwaysAutoResize);
        double currentPrice = data->getCurrentPrice();
        double openPrice = data->getCurrentOpen();
        double change = ((currentPrice - openPrice) / openPrice) * 100.0;

        // Display like a stock ticker
        ImGui::Text("Current Price: ");
        ImGui::SameLine();
        if (change >= 0) {
            ImGui::TextColored(ImVec4(0.0f, 0.9f,0.4f, 1.0f), "$%.2f (+%.2f%%)", currentPrice, change);
        } else {
            ImGui::TextColored(ImVec4(0.9f, 0.2f, 0.2f, 1.0f), "$%.2f (%.2f%%)", currentPrice, change);
        }

        ImGui::Separator();
        ImGui::Text("Open: $%.2f", openPrice);
        ImGui::Text("High: $%.2f", data->getCurrentPrice() > openPrice ? data->getCurrentPrice() : openPrice);
        ImGui::Text("Low: $%.2f", data->getCurrentPrice() < openPrice ? data->getCurrentPrice() : openPrice);
               
        ImGui::Separator();
        ImGui::Text("Data Points: %zu", data->getPriceHistory().size());
        
        if (ImGui::Button("Close This Window", ImVec2(200, 30))) {
            isVisible = false;
            glfwHideWindow(window);
        }
        
        ImGui::End();
    }
    
    void renderCandlestickChart() {
        ImGui::Begin("Candlestick Chart", nullptr, 
            ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoScrollbar);
        
        ImVec2 avail = ImGui::GetContentRegionAvail();
        
        if (ImPlot::BeginPlot("##CandleChart", ImVec2(-1, avail.y),
            ImPlotFlags_NoTitle | ImPlotFlags_NoBoxSelect)) {
            
            auto candles = data->getCandles();
            int totalCandles = candles.size();
            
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
            
            ImPlot::SetupAxis(ImAxis_X1, "Time", ImPlotAxisFlags_NoLabel);
            ImPlot::SetupAxis(ImAxis_Y1, "Price", ImPlotAxisFlags_AutoFit);
            ImPlot::SetupAxisLimits(ImAxis_X1, xMin, xMax, ImGuiCond_Always);
            
            double yMin = data->getPriceMin();
            double yMax = data->getPriceMax();
            ImPlot::SetupAxisLimits(ImAxis_Y1, yMin, yMax, ImGuiCond_Always);
            
            Candlestick liveCandle = data->getLiveCandle();
            plotter.plotCandlesticks(candles, &liveCandle, xMin, xMax);
            
            ImPlot::EndPlot();
        }
        
        ImGui::End();
    }


    
    /*void renderLinePlotChart() {
        ImGui::Begin("Line Plot", nullptr, 
            ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoScrollbar);
        
        ImVec2 avail = ImGui::GetContentRegionAvail();
        
        if (ImPlot::BeginPlot("##LineChart", ImVec2(-1, avail.y),
            ImPlotFlags_NoTitle | ImPlotFlags_NoBoxSelect)) {
            
            auto priceHistory = data->getPriceHistory();
            
            if (!priceHistory.empty()) {
                std::vector<double> xs, ys;
                for (const auto& pt : priceHistory) {
                    xs.push_back(pt.first);
                    ys.push_back(pt.second);
                }
                
                ImPlot::SetupAxis(ImAxis_X1, "Time", ImPlotAxisFlags_AutoFit);
                ImPlot::SetupAxis(ImAxis_Y1, "Price", ImPlotAxisFlags_AutoFit);
                
                ImPlot::PlotLine("Price", xs.data(), ys.data(), xs.size());
            }
            
            ImPlot::EndPlot();
        }
        
        // Add close button
        ImGui::Begin("Line Plot Controls", nullptr, ImGuiWindowFlags_NoCollapse);
        if (ImGui::Button("Close This Window", ImVec2(200, 30))) {
            isVisible = false;
            glfwHideWindow(window);
        }
        ImGui::End();
        
        ImGui::End();
    }*/  
         
void renderLinePlotChart() {
    ImGui::Begin("Line Plot", nullptr, 
        ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoScrollbar);
    
    ImVec2 avail = ImGui::GetContentRegionAvail();
    
    if (ImPlot::BeginPlot("##LineChart", ImVec2(-1, avail.y),
        ImPlotFlags_NoTitle | ImPlotFlags_NoBoxSelect)) {
        
        // Get all price history data
        auto priceHistory = data->getPriceHistory();
        
        if (!priceHistory.empty()) {
            // Convert to vectors for plotting
            std::vector<double> xs, ys;
            xs.reserve(priceHistory.size());
            ys.reserve(priceHistory.size());
            
            for (const auto& pt : priceHistory) {
                xs.push_back(pt.first);
                ys.push_back(pt.second);
            }

            int totalPoints = xs.size();
            double xMax = (double)totalPoints;
            double xMin = std::max(0.0, xMax - visibleCandles); // Use the slider value
            
            // Setup axes with auto-fit
            ImPlot::SetupAxis(ImAxis_X1, "Time", ImPlotAxisFlags_AutoFit);
            ImPlot::SetupAxis(ImAxis_Y1, "Price", ImPlotAxisFlags_AutoFit);
            
            
            // Plot the full price history as a line (like Google Finance chart)
            ImPlot::PlotLine("Price", xs.data(), ys.data(), xs.size());
            
            // Add a marker at the current price point
            if (!ys.empty()) {
                // Get the last price point
                double lastX = xs.back();
                double lastY = ys.back();
                
                // For older ImPlot versions, we can't set marker style directly
                // We'll plot the same point with a different color to act as a marker
                // First, plot a small scatter point at the current price
                //ImPlot::SetNextLineStyle(IM_COL32(0, 200, 255, 200), 2.0f);
                ImPlotSpec currentPriceSpec;
                currentPriceSpec.LineColor = ImVec4(0.0f, 0.784f, 1.0f, 0.784f);
                currentPriceSpec.LineWeight = 2.0f;
                ImPlot::PlotLine("##CurrentPriceLine", &lastX, &lastY, 1, currentPriceSpec);
                
                // Add a horizontal line at current price
                // Get plot limits using the correct signature
                ImPlotRect limits = ImPlot::GetPlotLimits(ImAxis_X1, ImAxis_Y1);
                double xMin = limits.X.Min;
                double xMax = limits.X.Max;
                
                // Create horizontal line data
                //std::vector<double> hx = {xMin, xMax};
                //std::vector<double> hy = {lastY, lastY};
                std::vector<double> hx = {-1e9, 1e9}; // Extends all the way left and right
                std::vector<double> hy = {lastY, lastY};
                
                // Plot horizontal line
                //ImPlot::SetNextLineStyle(IM_COL32(255, 255, 255, 80), 1.0f);
                //ImPlotSpec priceLevelSpec;
                //priceLevelSpec.LineColor = ImVec4(1.0f, 1.0f, 1.0f, 0.314f);
                //priceLevelSpec.LineWeight = 1.0f;
                //ImPlot::PlotLine("##PriceLevel", hx.data(), hy.data(), 2, priceLevelSpec);
                // 1. Setup the main Price History Line style
                ImPlotSpec priceHistorySpec;

                // Distinct Green Line (RGBA: 0.0f, 0.8f, 0.3f, 1.0f)
                priceHistorySpec.LineColor = ImVec4(0.0f, 0.8f, 0.3f, 1.0f);
                priceHistorySpec.LineWeight = 2.0f;

                // Shaded under-fill style configuration
                priceHistorySpec.FillColor = ImVec4(0.0f, 0.8f, 0.3f, 1.0f); 
                priceHistorySpec.FillAlpha = 0.15f; // Low opacity for a subtle gradient/shade

                // CRITICAL: You must enable the Shaded flag so ImPlot renders the area fill
                priceHistorySpec.Flags = ImPlotLineFlags_Shaded;

                // 2. Pass the spec structure into your main line plot
                ImPlot::PlotLine("Price", xs.data(), ys.data(), xs.size(), priceHistorySpec);

            }
            
            // Add data point count info using the correct Annotation API
            double yPos = ys.back() + (data->getPriceMax() - data->getPriceMin()) * 0.05;
            ImVec4 textColor(1.0f, 1.0f, 1.0f, 0.8f);
            char buffer[64];
            snprintf(buffer, sizeof(buffer), "Points: %zu", priceHistory.size());
            ImPlot::Annotation(priceHistory.size() / 2.0, yPos, textColor, ImVec2(0, 0), false, buffer);
        } else {
            // If no data yet, set up axes anyway
            ImPlot::SetupAxis(ImAxis_X1, "Time", ImPlotAxisFlags_AutoFit);
            ImPlot::SetupAxis(ImAxis_Y1, "Price", ImPlotAxisFlags_AutoFit);
        }
        
        ImPlot::EndPlot();
    }
    
    ImGui::End();
}
         
     
    bool isWindowVisible() const { return isVisible; }
    void show() { 
        isVisible = true; 
        glfwShowWindow(window);
    }
    GLFWwindow* getWindow() const { return window; }
};

// Main application controller
class ApplicationController {
private:
    std::atomic<bool> running;
    std::atomic<bool> terminalActive;
    std::shared_ptr<MarketData> marketData;
    MarketSimulator simulator;
    std::unique_ptr<WindowRenderer> candlestickRenderer;
    std::unique_ptr<WindowRenderer> linePlotRenderer;
    std::thread terminalThread;
    GLFWwindow* hiddenContextWindow; // Hidden window for OpenGL context sharing
    
public:
    ApplicationController() 
        : running(true), terminalActive(true),
          marketData(std::make_shared<MarketData>(200)),
          hiddenContextWindow(nullptr) {}
    
    void initialize() {
        // CRITICAL: Create a hidden window first to establish OpenGL context
        glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
        hiddenContextWindow = glfwCreateWindow(1, 1, "Hidden Context", NULL, NULL);
        if (!hiddenContextWindow) {
            throw std::runtime_error("Failed to create hidden context window");
        }
        glfwMakeContextCurrent(hiddenContextWindow);
        
        // create visible windows with shared context
        glfwWindowHint(GLFW_VISIBLE, GLFW_TRUE);
        
        GLFWwindow* candleWin = glfwCreateWindow(1200, 800, "Candlestick Chart", NULL, hiddenContextWindow);
        if (!candleWin) {
            glfwDestroyWindow(hiddenContextWindow);
            throw std::runtime_error("Failed to create candlestick window");
        }
        
        GLFWwindow* lineWin = glfwCreateWindow(1200, 800, "Line Plot", NULL, hiddenContextWindow);
        if (!lineWin) {
            glfwDestroyWindow(candleWin);
            glfwDestroyWindow(hiddenContextWindow);
            throw std::runtime_error("Failed to create line plot window");
        }
        
        // Create separate renderers for each window
        // Each will set up its own ImGui context with proper OpenGL context
        candlestickRenderer = std::make_unique<WindowRenderer>(candleWin, 
            "Candlestick Chart", marketData);
        linePlotRenderer = std::make_unique<WindowRenderer>(lineWin, 
            "Line Plot", marketData);
        
        // Start terminal display thread
        terminalThread = std::thread(terminalDisplayThread, 
                                    marketData, 
                                    std::ref(running), 
                                    std::ref(terminalActive));
    }
    
    void run() {
        auto lastTime = std::chrono::steady_clock::now();
        double candleTimer = 0.0;
        const double candleDuration = 2.0;
        
        while (running) {
            auto currentTime = std::chrono::steady_clock::now();
            double deltaTime = std::chrono::duration<double>(currentTime - lastTime).count();
            lastTime = currentTime;
            deltaTime = std::min(deltaTime, 0.033);
            
            // Update market simulation
            simulator.updateMarket(deltaTime);
            marketData->updatePrice(simulator.getCurrentPrice());
            
            // Add price point for line plot
            double candleIndex = (double)marketData->getCandleCount();
            marketData->addPricePoint(candleIndex, simulator.getCurrentPrice());
            
            // Handle candle completion
            candleTimer += deltaTime;
            if (candleTimer >= candleDuration) {
                candleTimer -= candleDuration;
                Candlestick candle = simulator.completeCurrentCandle(
                    marketData->getCandleCounter());
                marketData->addCandle(candle);
                marketData->startNewCandle();
                simulator.resetCandle();
            }
            
            // Render each window if visible
            candlestickRenderer->render();
            linePlotRenderer->render();
            
            // Process events
            glfwPollEvents();
            
            // Check for window close events
            if (candlestickRenderer->isWindowVisible() && 
                glfwWindowShouldClose(candlestickRenderer->getWindow())) {
                glfwHideWindow(candlestickRenderer->getWindow());
            }
            if (linePlotRenderer->isWindowVisible() && 
                glfwWindowShouldClose(linePlotRenderer->getWindow())) {
                glfwHideWindow(linePlotRenderer->getWindow());
            }
            
            // Check if all windows are closed
            if (!candlestickRenderer->isWindowVisible() && 
                !linePlotRenderer->isWindowVisible()) {
                running = false;
            }
            
            // Check for ESC key on either window
            if (candlestickRenderer->isWindowVisible()) {
                glfwMakeContextCurrent(candlestickRenderer->getWindow());
                if (glfwGetKey(candlestickRenderer->getWindow(), 
                              GLFW_KEY_ESCAPE) == GLFW_PRESS) {
                    running = false;
                }
            }
            if (linePlotRenderer->isWindowVisible()) {
                glfwMakeContextCurrent(linePlotRenderer->getWindow());
                if (glfwGetKey(linePlotRenderer->getWindow(), 
                              GLFW_KEY_ESCAPE) == GLFW_PRESS) {
                    running = false;
                }
            }
            
            // Small sleep to prevent 100% CPU usage
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        
        cleanup();
    }
    
    void cleanup() {
        terminalActive = false;
        if (terminalThread.joinable()) {
            terminalThread.join();
        }
        
        // Destroy renderers first (they cleanup their ImGui contexts)
        candlestickRenderer.reset();
        linePlotRenderer.reset();
        
        // Destroy the hidden context window
        if (hiddenContextWindow) {
            glfwDestroyWindow(hiddenContextWindow);
        }
        
        glfwTerminate();
    }
};

int main() {
    if (!glfwInit()) {
        std::cerr << "Failed to initialize GLFW" << std::endl;
        return 1;
    }
    
    // Set OpenGL version
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    
    try {
        ApplicationController app;
        app.initialize();
        app.run();
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "Error: " << e.what() << std::endl;
        return 1;
    }
}

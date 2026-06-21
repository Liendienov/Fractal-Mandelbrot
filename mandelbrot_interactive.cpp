// ============================================================================
// mandelbrot_interactive.cpp - ИНТЕРАКТИВНАЯ ВЕРСИЯ С УПРАВЛЕНИЕМ
// Компиляция: g++ -std=c++23 -O2 mandelbrot_interactive.cpp -o mandelbrot.exe -lvulkan-1 -lglfw3 -lgdi32 -lopengl32 -luser32 -lkernel32
// ============================================================================

// ============================================================================
// БИБЛИОТЕКИ - что зачем нужно
// ============================================================================

#include <iostream>     // Для вывода в консоль: std::cout, std::cerr, std::endl
#include <vector>       // Динамический массив: std::vector - используется для хранения буферов, шейдеров
#include <string>       // Работа со строками: std::string - для путей к файлам, сообщений
#include <chrono>       // Измерение времени: std::chrono - для FPS и анимации
#include <thread>       // Управление потоками: std::this_thread::sleep_for - для ограничения FPS
#include <array>        // Статический массив фиксированного размера: std::array - для цветов
#include <cstdint>      // Целочисленные типы фиксированного размера: uint32_t, int32_t
#include <cstring>      // Работа с памятью: memcpy, memset - для копирования данных в буферы
#include <cmath>        // Математика: std::abs, std::pow - используется в расчетах (хоть и не напрямую)
#include <stdexcept>    // Исключения: std::runtime_error - для обработки ошибок
#include <algorithm>    // Алгоритмы: std::min, std::max - для ограничения значений
#include <fstream>      // Файловый ввод/вывод: std::ofstream, std::ifstream - для записи/чтения шейдеров
#include <sstream>      // Строковые потоки: std::stringstream - для форматирования
#include <cstdlib>      // Системные функции: system() - для вызова компилятора шейдеров

// ============================================================================
// VULKAN И GLFW - основные библиотеки графики
// ============================================================================

#include <vulkan/vulkan.hpp>   // Vulkan C++ обертка (Vulkan-Hpp)
                               // Предоставляет удобный C++ интерфейс к Vulkan API
                               // Все классы в пространстве имен vk::
                               // vk::Instance, vk::Device, vk::Buffer и т.д.

#include <GLFW/glfw3.h>        // GLFW - создание окна и обработка ввода
                               // Кроссплатформенная библиотека для окон, мыши, клавиатуры
                               // Предоставляет GLFWwindow, функции glfwCreateWindow и т.д.

// ============================================================================
// КОНФИГУРАЦИЯ - настройки приложения
// ============================================================================

struct Config {
    // WIDTH и HEIGHT - разрешение экрана (Full HD)
    // Используется при создании окна, если не на весь экран
    static constexpr uint32_t WIDTH = 1920;
    static constexpr uint32_t HEIGHT = 1080;
    
    // TITLE - заголовок окна
    static constexpr const char* TITLE = "Mandelbrot Fractal - Interactive";
    
    // MAX_ITERATIONS - максимальное число итераций для фрактала
    // Чем больше - тем детальнее, но медленнее
    static constexpr uint32_t MAX_ITERATIONS = 512;
    
    // FRAMES_IN_FLIGHT - количество кадров в конвейере
    // Позволяет CPU и GPU работать параллельно (двойная/тройная буферизация)
    static constexpr uint32_t FRAMES_IN_FLIGHT = 2;
};

// ============================================================================
// СТРУКТУРЫ ДАННЫХ - форматы данных для GPU
// ============================================================================

// Vertex - вершина для рендеринга (прямоугольник)
struct Vertex {
    float pos[2];    // Позиция вершины: x, y (от -1 до 1)
    float uv[2];     // Текстурные координаты: u, v (от 0 до 1) - для отображения фрактала
};

// UniformBufferObject - данные, передаваемые в шейдер каждый кадр
// Выравнивание std140 - стандарт для Vulkan
struct UniformBufferObject {
    // Все поля должны идти в том же порядке, что и в шейдере
    float x_start;      // Левая граница комплексной плоскости
    float x_end;        // Правая граница
    float y_start;      // Нижняя граница
    float y_end;        // Верхняя граница
    int max_iterations; // Максимальное число итераций
    float time;         // Время (для анимации, пока не используется)
    float zoom;         // Увеличение (пока не используется)
    float pan_x;        // Сдвиг по X (пока не используется)
    float pan_y;        // Сдвиг по Y (пока не используется)
    
    // Padding - выравнивание для std140 (3 float'а = 12 байт)
    // Нужно чтобы структура была кратна 16 байтам
    float _padding[3];  // Дополнительные байты для выравнивания
};

// static_assert - проверка размера структуры на этапе компиляции
// Должно быть 48 байт (9 float'ов + padding = 12 * 4 = 48)
static_assert(sizeof(UniformBufferObject) == 48, "UniformBufferObject size mismatch!");

// ============================================================================
// ШЕЙДЕРЫ - код, выполняемый на GPU
// ============================================================================

// Вершинный шейдер - обрабатывает каждую вершину
// Трансформирует координаты и передает UV координаты
static const char* VERT_SHADER = R"(
#version 450  // Версия GLSL (OpenGL Shading Language) для Vulkan

// Входные данные: позиция вершины и UV координаты
// layout(location = 0) - привязка к вершине 0
layout(location = 0) in vec2 inPosition;
layout(location = 1) in vec2 inUV;

// Выходные данные: UV координаты для фрагментного шейдера
layout(location = 0) out vec2 fragUV;

void main() {
    // gl_Position - стандартная переменная, позиция вершины
    // vec4(inPosition, 0.0, 1.0) - преобразуем 2D в 4D
    gl_Position = vec4(inPosition, 0.0, 1.0);
    fragUV = inUV;  // Передаем UV координаты
}
)";

// Фрагментный шейдер - обрабатывает каждый пиксель
// Вычисляет цвет пикселя по формулам Мандельброта
static const char* FRAG_SHADER = R"(
#version 450

// Входные данные от вершинного шейдера
layout(location = 0) in vec2 fragUV;

// Выходные данные - цвет пикселя
layout(location = 0) out vec4 outColor;

// Uniform Buffer - данные от CPU
// layout(set = 0, binding = 0) - набор 0, привязка 0
layout(set = 0, binding = 0) uniform Uniforms {
    float x_start;
    float x_end;
    float y_start;
    float y_end;
    int max_iterations;
    float time;
    float zoom;
    float pan_x;
    float pan_y;
} ubo;

// Функция вычисления Мандельброта
// Возвращает число итераций до выхода за пределы
int mandelbrot(float real, float imag) {
    float zReal = 0.0;  // Действительная часть Z
    float zImag = 0.0;  // Мнимая часть Z
    
    // Итерируем до max_iterations
    for (int i = 0; i < ubo.max_iterations; i++) {
        float r2 = zReal * zReal;  // Квадрат действительной части
        float i2 = zImag * zImag;  // Квадрат мнимой части
        
        // Если |Z|^2 > 4, точка уходит в бесконечность
        if (r2 + i2 > 4.0) return i;
        
        // Формула Мандельброта: Z = Z^2 + C
        // zImag = 2 * zReal * zImag + imag (мнимая часть)
        zImag = 2.0 * zReal * zImag + imag;
        // zReal = zReal^2 - zImag^2 + real (действительная часть)
        zReal = r2 - i2 + real;
    }
    return ubo.max_iterations;  // Точка внутри множества
}

// Функция преобразования HSV в RGB
// h - оттенок, s - насыщенность, v - яркость
vec3 hsv2rgb(float h, float s, float v) {
    vec4 t = vec4(1.0, 2.0/3.0, 1.0/3.0, 3.0);
    vec3 p = abs(fract(vec3(h) + t.xyz) * 6.0 - vec3(t.w));
    return v * mix(vec3(t.x), clamp(p - vec3(t.x), 0.0, 1.0), s);
}

// Главная функция фрагментного шейдера
void main() {
    // Преобразуем UV координаты в координаты комплексной плоскости
    // fragUV.x от 0 до 1 -> x от x_start до x_end
    float x = ubo.x_start + fragUV.x * (ubo.x_end - ubo.x_start);
    // fragUV.y от 0 до 1 -> y от y_start до y_end (переворачиваем)
    float y = ubo.y_start + (1.0 - fragUV.y) * (ubo.y_end - ubo.y_start);
    
    // Вычисляем фрактал
    int iter = mandelbrot(x, y);
    
    // Если точка внутри множества - черный цвет
    if (iter == ubo.max_iterations) {
        outColor = vec4(0.0, 0.0, 0.0, 1.0);
    } else {
        // Иначе цвет в зависимости от числа итераций
        float t = float(iter) / float(ubo.max_iterations);
        vec3 color = hsv2rgb(t * 0.8 + 0.1, 0.9, 0.5 + t * 0.5);
        outColor = vec4(color, 1.0);
    }
}
)";

// ============================================================================
// КЛАСС ПРИЛОЖЕНИЯ - основная логика
// ============================================================================

class MandelbrotApp {
private:
    // ========================================================================
    // ОКНО И ВУЛКАН
    // ========================================================================
    
    GLFWwindow* window = nullptr;  // Указатель на окно GLFW
    
    // Vulkan объекты (в порядке создания)
    vk::Instance instance;         // Экземпляр Vulkan - связь с драйвером
    vk::PhysicalDevice physicalDevice;  // Физическое устройство (видеокарта)
    vk::Device device;             // Логическое устройство - интерфейс к GPU
    vk::SurfaceKHR surface;        // Поверхность для отображения (связана с окном)
    vk::SwapchainKHR swapchain;    // Цепочка обмена - буферы для отображения
    vk::Format swapchainFormat;    // Формат пикселей (B8G8R8A8)
    vk::Extent2D swapchainExtent;  // Размер цепочки обмена
    
    vk::RenderPass renderPass;     // Проход рендеринга - описание этапов
    vk::PipelineLayout pipelineLayout;  // Макет пайплайна - связывает ресурсы
    vk::Pipeline graphicsPipeline;      // Графический пайплайн - весь конвейер рендеринга
    
    vk::CommandPool commandPool;   // Пул команд - выделяет память для команд
    std::vector<vk::CommandBuffer> commandBuffers;  // Буферы команд - инструкции для GPU
    std::vector<vk::Framebuffer> framebuffers;      // Буферы кадров - связаны с изображениями
    std::vector<vk::ImageView> imageViews;          // Представления изображений
    
    // ========================================================================
    // ДЕСКРИПТОРЫ - связывают ресурсы с шейдерами
    // ========================================================================
    
    vk::DescriptorPool descriptorPool;           // Пул дескрипторов - выделяет память
    vk::DescriptorSetLayout descriptorSetLayout; // Макет набора дескрипторов
    std::vector<vk::DescriptorSet> descriptorSets; // Наборы дескрипторов
    std::vector<vk::Buffer> uniformBuffers;      // Uniform буферы (по одному на кадр)
    std::vector<vk::DeviceMemory> uniformBuffersMemory;  // Память для буферов
    std::vector<void*> uniformBuffersMapped;     // Отображенная память (доступна из CPU)
    
    // ========================================================================
    // ВЕРТИННЫЙ БУФЕР
    // ========================================================================
    
    vk::Buffer vertexBuffer;          // Буфер вершин
    vk::DeviceMemory vertexBufferMemory;  // Память для буфера
    
    // ========================================================================
    // СИНХРОНИЗАЦИЯ
    // ========================================================================
    
    std::vector<vk::Semaphore> imageAvailableSemaphores;  // Семафоры - изображение готово
    std::vector<vk::Semaphore> renderFinishedSemaphores;  // Семафоры - рендеринг завершен
    std::vector<vk::Fence> inFlightFences;                // Заборы - синхронизация CPU/GPU
    uint32_t currentFrame = 0;  // Текущий кадр (для двойной буферизации)
    bool framebufferResized = false;  // Флаг изменения размера окна
    
    // ========================================================================
    // ПАРАМЕТРЫ ФРАКТАЛА
    // ========================================================================
    
    float xStart = -2.5f;  // Начало комплексной плоскости по X
    float xEnd = 1.5f;     // Конец комплексной плоскости по X
    float yStart = -1.5f;  // Начало по Y
    float yEnd = 1.5f;     // Конец по Y
    float zoom = 1.0f;     // Увеличение (пока не используется)
    float panX = 0.0f;     // Сдвиг по X (пока не используется)
    float panY = 0.0f;     // Сдвиг по Y (пока не используется)
    
    // ========================================================================
    // УПРАВЛЕНИЕ МЫШЬЮ
    // ========================================================================
    
    double lastMouseX = 0.0;  // Последняя позиция мыши X
    double lastMouseY = 0.0;  // Последняя позиция мыши Y
    bool mouseDragging = false;  // Флаг перетаскивания
    bool needsUpdate = true;  // Флаг необходимости обновления
    
    // ========================================================================
    // ШЕЙДЕРЫ В SPIR-V
    // ========================================================================
    
    std::vector<uint32_t> vertShaderCode;  // Байт-код вершинного шейдера
    std::vector<uint32_t> fragShaderCode;  // Байт-код фрагментного шейдера

public:
    // ========================================================================
    // КОНСТРУКТОР
    // ========================================================================
    
    MandelbrotApp() {
        // Вывод приветствия и управления в консоль
        std::cout << "========================================\n";
        std::cout << "  MANDELBROT FRACTAL RENDERER\n";
        std::cout << "  Vulkan C++23 | GPU Accelerated\n";
        std::cout << "========================================\n\n";
        std::cout << "Controls:\n";
        std::cout << "  - Scroll: Zoom in/out\n";
        std::cout << "  - Drag: Pan\n";
        std::cout << "  - R: Reset view\n";
        std::cout << "  - ESC: Exit\n\n";
        
        // Инициализация всех компонентов (порядок важен!)
        initWindow();        // 1. Создаем окно
        initVulkan();        // 2. Инициализируем Vulkan
        compileShaders();    // 3. Компилируем шейдеры
        
        // Создаем ресурсы Vulkan (порядок важен!)
        initSwapchain();         // 4. Цепочка обмена
        initRenderPass();        // 5. Проход рендеринга
        initDescriptorSetLayout(); // 6. Макет дескрипторов
        initGraphicsPipeline();  // 7. Графический пайплайн
        initFramebuffers();      // 8. Буферы кадров
        initCommandPool();       // 9. Пул команд
        createVertexBuffer();    // 10. Буфер вершин
        initUniformBuffers();    // 11. Uniform буферы
        initDescriptorSets();    // 12. Наборы дескрипторов
        initCommandBuffers();    // 13. Буферы команд
        initSyncObjects();       // 14. Объекты синхронизации
        
        std::cout << "Initialization complete!\n\n";
    }

    // ========================================================================
    // ДЕСТРУКТОР
    // ========================================================================
    
    ~MandelbrotApp() {
        cleanup();  // Освобождаем все ресурсы
    }

    // ========================================================================
    // ГЛАВНЫЙ ЦИКЛ
    // ========================================================================
    
    void run() {
        std::cout << "Starting render loop...\n";
        
        auto lastTime = std::chrono::high_resolution_clock::now();
        uint32_t frameCount = 0;
        
        // Основной цикл - пока окно открыто
        while (!glfwWindowShouldClose(window)) {
            glfwPollEvents();  // Обрабатываем события (мышь, клавиатура)
            handleInput();     // Обрабатываем ввод
            
            // Если окно изменило размер - пересоздаем цепочку обмена
            if (framebufferResized) {
                recreateSwapchain();
                framebufferResized = false;
            }
            
            drawFrame();  // Рендерим кадр
            frameCount++;
            
            // Подсчет FPS раз в секунду
            auto now = std::chrono::high_resolution_clock::now();
            auto duration = std::chrono::duration_cast<std::chrono::milliseconds>(now - lastTime);
            if (duration.count() >= 1000) {
                std::cout << "\rFPS: " << frameCount << "     " << std::flush;
                frameCount = 0;
                lastTime = now;
            }
            
            // Ограничение FPS до ~60 (если нужно)
            if (duration.count() < 16) {
                std::this_thread::sleep_for(std::chrono::milliseconds(16 - duration.count()));
            }
            lastTime = now;
        }
        
        device.waitIdle();  // Ждем завершения всех операций GPU
        std::cout << "\n\nRender loop finished.\n";
    }

private:
    // ========================================================================
    // 1. ИНИЦИАЛИЗАЦИЯ ОКНА
    // ========================================================================
    
    void initWindow() {
        glfwInit();  // Инициализация GLFW
        
        // Настройки окна
        glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);  // Без OpenGL
        glfwWindowHint(GLFW_RESIZABLE, GLFW_TRUE);     // Можно изменять размер
        glfwWindowHint(GLFW_MAXIMIZED, GLFW_TRUE);     // Развернуть на весь экран
        
        // Создаем окно
        window = glfwCreateWindow(Config::WIDTH, Config::HEIGHT, Config::TITLE, nullptr, nullptr);
        
        // Сохраняем указатель на приложение в окне (для колбэков)
        glfwSetWindowUserPointer(window, this);
        
        // Устанавливаем колбэки
        glfwSetFramebufferSizeCallback(window, framebufferResizeCallback);  // Изменение размера
        glfwSetScrollCallback(window, scrollCallback);                     // Скролл мыши
        glfwSetMouseButtonCallback(window, mouseButtonCallback);           // Кнопки мыши
        glfwSetCursorPosCallback(window, cursorPosCallback);               // Движение мыши
    }

    // ========================================================================
    // 2. ИНИЦИАЛИЗАЦИЯ VULKAN
    // ========================================================================
    
    void initVulkan() {
        createInstance();      // Создаем экземпляр Vulkan
        createSurface();       // Создаем поверхность
        pickPhysicalDevice();  // Выбираем видеокарту
        createLogicalDevice(); // Создаем логическое устройство
    }

    void createInstance() {
        // Информация о приложении
        vk::ApplicationInfo appInfo(
            "Mandelbrot",                // Имя приложения
            VK_MAKE_VERSION(1, 0, 0),    // Версия
            "NoEngine",                  // Имя движка
            VK_MAKE_VERSION(1, 0, 0),    // Версия движка
            VK_API_VERSION_1_0           // Версия Vulkan API
        );
        
        // Расширения (нужны для GLFW)
        auto extensions = getRequiredExtensions();
        
        // Создаем экземпляр
        vk::InstanceCreateInfo createInfo(
            vk::InstanceCreateFlags(),
            &appInfo,
            0, nullptr,
            static_cast<uint32_t>(extensions.size()), extensions.data()
        );
        
        instance = vk::createInstance(createInfo);
    }

    void createSurface() {
        // Создаем поверхность Vulkan из окна GLFW
        VkSurfaceKHR rawSurface;
        if (glfwCreateWindowSurface(instance, window, nullptr, &rawSurface) != VK_SUCCESS) {
            throw std::runtime_error("Failed to create surface");
        }
        surface = vk::SurfaceKHR(rawSurface);
    }

    void pickPhysicalDevice() {
        // Получаем список всех GPU
        auto devices = instance.enumeratePhysicalDevices();
        if (devices.empty()) throw std::runtime_error("No GPU found!");
        
        // Ищем дискретную видеокарту (NVIDIA, AMD)
        for (const auto& dev : devices) {
            if (dev.getProperties().deviceType == vk::PhysicalDeviceType::eDiscreteGpu) {
                physicalDevice = dev;
                break;
            }
        }
        // Если нет дискретной - берем первую попавшуюся
        if (!physicalDevice) physicalDevice = devices[0];
        
        // Выводим имя GPU
        auto props = physicalDevice.getProperties();
        std::cout << "GPU: " << props.deviceName << "\n";
    }

    void createLogicalDevice() {
        // Находим очередь, поддерживающую графику
        auto queueFamilies = physicalDevice.getQueueFamilyProperties();
        uint32_t graphicsFamily = 0;
        for (uint32_t i = 0; i < queueFamilies.size(); i++) {
            if (queueFamilies[i].queueFlags & vk::QueueFlagBits::eGraphics) {
                graphicsFamily = i;
                break;
            }
        }
        
        // Настройка очереди
        float priority = 1.0f;
        vk::DeviceQueueCreateInfo queueInfo({}, graphicsFamily, 1, &priority);
        
        // Расширения для цепочки обмена
        const char* extensions[] = {VK_KHR_SWAPCHAIN_EXTENSION_NAME};
        
        // Создаем устройство
        vk::DeviceCreateInfo createInfo({}, 1, &queueInfo, 0, nullptr, 1, extensions);
        device = physicalDevice.createDevice(createInfo);
    }

    std::vector<const char*> getRequiredExtensions() {
        // Расширения, необходимые для GLFW
        uint32_t count;
        auto extensions = glfwGetRequiredInstanceExtensions(&count);
        return std::vector<const char*>(extensions, extensions + count);
    }

    // ========================================================================
    // 3. КОМПИЛЯЦИЯ ШЕЙДЕРОВ
    // ========================================================================
    
    bool compileShaders() {
        std::cout << "Compiling shaders...\n";
        
        // Записываем шейдеры во временные файлы
        std::ofstream vertFile("shader.vert");
        vertFile << VERT_SHADER;
        vertFile.close();
        
        std::ofstream fragFile("shader.frag");
        fragFile << FRAG_SHADER;
        fragFile.close();
        
        bool success = false;
        std::string glslangPath = findGlslangValidator();
        
        // Компилируем через glslangValidator
        if (!glslangPath.empty()) {
            std::string cmd = glslangPath + " -V -G --target-env vulkan1.0 shader.vert -o vert.spv";
            if (system(cmd.c_str()) == 0) {
                cmd = glslangPath + " -V -G --target-env vulkan1.0 shader.frag -o frag.spv";
                if (system(cmd.c_str()) == 0) {
                    success = true;
                }
            }
        }
        
        if (success) {
            // Читаем скомпилированный SPIR-V
            vertShaderCode = readShaderFile("vert.spv");
            fragShaderCode = readShaderFile("frag.spv");
            std::cout << "Shaders compiled successfully!\n";
            std::cout << "Vertex shader size: " << vertShaderCode.size() << " words\n";
            std::cout << "Fragment shader size: " << fragShaderCode.size() << " words\n";
        } else {
            std::cerr << "Failed to compile shaders!\n";
        }
        
        // Удаляем временные файлы
        std::remove("shader.vert");
        std::remove("shader.frag");
        std::remove("vert.spv");
        std::remove("frag.spv");
        
        return success;
    }

    std::string findGlslangValidator() {
        // Поиск компилятора шейдеров в различных местах
        std::vector<std::string> paths = {
            "glslangValidator",
            "glslangValidator.exe"
        };
        
        // Проверяем переменную окружения VULKAN_SDK
        const char* vulkanSdk = std::getenv("VULKAN_SDK");
        if (vulkanSdk) {
            paths.insert(paths.begin(), std::string(vulkanSdk) + "/Bin/glslangValidator.exe");
            paths.insert(paths.begin(), std::string(vulkanSdk) + "/bin/glslangValidator.exe");
        }
        
        // Стандартные пути
        paths.push_back("C:/VulkanSDK/Bin/glslangValidator.exe");
        paths.push_back("C:/Program Files/VulkanSDK/Bin/glslangValidator.exe");
        
        for (const auto& path : paths) {
            std::ifstream test(path);
            if (test.good()) {
                test.close();
                return path;
            }
            test.close();
        }
        
        return "";
    }

    std::vector<uint32_t> readShaderFile(const std::string& filename) {
        // Чтение бинарного SPIR-V файла
        std::ifstream file(filename, std::ios::binary | std::ios::ate);
        if (!file.is_open()) {
            throw std::runtime_error("Failed to open shader file: " + filename);
        }
        
        size_t size = file.tellg();
        if (size == 0) {
            throw std::runtime_error("Shader file is empty: " + filename);
        }
        
        // Читаем как массив 32-битных слов
        std::vector<uint32_t> data(size / sizeof(uint32_t));
        file.seekg(0);
        file.read(reinterpret_cast<char*>(data.data()), size);
        file.close();
        
        return data;
    }

    // ========================================================================
    // 4. ВЕРШИННЫЙ БУФЕР
    // ========================================================================
    
    void createVertexBuffer() {
        // 4 вершины для прямоугольника (треугольный фан)
        std::vector<Vertex> vertices = {
            {{-1.0f, -1.0f}, {0.0f, 0.0f}},  // Нижний левый
            {{ 1.0f, -1.0f}, {1.0f, 0.0f}},  // Нижний правый
            {{-1.0f,  1.0f}, {0.0f, 1.0f}},  // Верхний левый
            {{ 1.0f,  1.0f}, {1.0f, 1.0f}}   // Верхний правый
        };
        
        vk::DeviceSize bufferSize = sizeof(vertices[0]) * vertices.size();
        
        // Создаем буфер
        vk::BufferCreateInfo bufferInfo(
            vk::BufferCreateFlags(),
            bufferSize,
            vk::BufferUsageFlagBits::eVertexBuffer,  // Используется как вершинный буфер
            vk::SharingMode::eExclusive
        );
        vertexBuffer = device.createBuffer(bufferInfo);
        
        // Выделяем память
        auto memReqs = device.getBufferMemoryRequirements(vertexBuffer);
        vk::MemoryAllocateInfo allocInfo(
            memReqs.size,
            findMemoryType(memReqs.memoryTypeBits,
                vk::MemoryPropertyFlagBits::eHostVisible |    // Доступно из CPU
                vk::MemoryPropertyFlagBits::eHostCoherent)    // Согласованная память
        );
        vertexBufferMemory = device.allocateMemory(allocInfo);
        device.bindBufferMemory(vertexBuffer, vertexBufferMemory, 0);
        
        // Копируем данные
        void* data = device.mapMemory(vertexBufferMemory, 0, bufferSize);
        memcpy(data, vertices.data(), bufferSize);
        device.unmapMemory(vertexBufferMemory);
        
        std::cout << "Vertex buffer created: " << vertices.size() << " vertices\n";
    }

    // ========================================================================
    // 5. ЦЕПОЧКА ОБМЕНА
    // ========================================================================
    
    void initSwapchain() {
        // Получаем возможности поверхности
        auto capabilities = physicalDevice.getSurfaceCapabilitiesKHR(surface);
        auto formats = physicalDevice.getSurfaceFormatsKHR(surface);
        
        // Выбираем формат (B8G8R8A8)
        swapchainFormat = vk::Format::eB8G8R8A8Srgb;
        for (const auto& format : formats) {
            if (format.format == vk::Format::eB8G8R8A8Srgb) {
                swapchainFormat = format.format;
                break;
            }
        }
        
        // Размер цепочки обмена
        if (capabilities.currentExtent.width != UINT32_MAX) {
            swapchainExtent = capabilities.currentExtent;
        } else {
            int w, h;
            glfwGetFramebufferSize(window, &w, &h);
            swapchainExtent = vk::Extent2D(static_cast<uint32_t>(w), static_cast<uint32_t>(h));
        }
        
        // Количество изображений (min + 1 для двойной буферизации)
        uint32_t imageCount = capabilities.minImageCount + 1;
        if (capabilities.maxImageCount > 0 && imageCount > capabilities.maxImageCount) {
            imageCount = capabilities.maxImageCount;
        }
        
        // Создаем цепочку обмена
        vk::SwapchainCreateInfoKHR createInfo(
            vk::SwapchainCreateFlagsKHR(),
            surface, imageCount,
            swapchainFormat, vk::ColorSpaceKHR::eSrgbNonlinear,
            swapchainExtent,
            1, vk::ImageUsageFlagBits::eColorAttachment,
            vk::SharingMode::eExclusive,
            0, nullptr,
            capabilities.currentTransform,
            vk::CompositeAlphaFlagBitsKHR::eOpaque,
            vk::PresentModeKHR::eFifo,  // Вертикальная синхронизация
            VK_TRUE,
            nullptr
        );
        swapchain = device.createSwapchainKHR(createInfo);
        
        // Создаем представления изображений
        createImageViews();
    }

    void createImageViews() {
        auto images = device.getSwapchainImagesKHR(swapchain);
        imageViews.resize(images.size());
        
        for (size_t i = 0; i < images.size(); i++) {
            vk::ImageViewCreateInfo createInfo(
                vk::ImageViewCreateFlags(),
                images[i],
                vk::ImageViewType::e2D,
                swapchainFormat,
                vk::ComponentMapping(),
                vk::ImageSubresourceRange(vk::ImageAspectFlagBits::eColor, 0, 1, 0, 1)
            );
            imageViews[i] = device.createImageView(createInfo);
        }
    }

    // ========================================================================
    // 6. ПРОХОД РЕНДЕРИНГА
    // ========================================================================
    
    void initRenderPass() {
        // Описание цвета (прикрепление)
        vk::AttachmentDescription colorAttachment(
            vk::AttachmentDescriptionFlags(),
            swapchainFormat,
            vk::SampleCountFlagBits::e1,
            vk::AttachmentLoadOp::eClear,     // Очищать перед рендерингом
            vk::AttachmentStoreOp::eStore,    // Сохранять после рендеринга
            vk::AttachmentLoadOp::eDontCare,
            vk::AttachmentStoreOp::eDontCare,
            vk::ImageLayout::eUndefined,
            vk::ImageLayout::ePresentSrcKHR   // После рендеринга - показывать
        );
        
        vk::AttachmentReference colorRef(0, vk::ImageLayout::eColorAttachmentOptimal);
        
        // Подпроход (один)
        vk::SubpassDescription subpass(
            vk::SubpassDescriptionFlags(),
            vk::PipelineBindPoint::eGraphics,
            0, nullptr,
            1, &colorRef
        );
        
        // Зависимость подпроходов
        vk::SubpassDependency dependency(
            VK_SUBPASS_EXTERNAL, 0,
            vk::PipelineStageFlagBits::eColorAttachmentOutput,
            vk::PipelineStageFlagBits::eColorAttachmentOutput,
            vk::AccessFlags(),
            vk::AccessFlagBits::eColorAttachmentWrite
        );
        
        vk::RenderPassCreateInfo createInfo(
            vk::RenderPassCreateFlags(),
            1, &colorAttachment,
            1, &subpass,
            1, &dependency
        );
        renderPass = device.createRenderPass(createInfo);
    }

    // ========================================================================
    // 7. МАКЕТ ДЕСКРИПТОРОВ
    // ========================================================================
    
    void initDescriptorSetLayout() {
        // Uniform буфер - привязка 0, используется фрагментным шейдером
        vk::DescriptorSetLayoutBinding binding(
            0,                                    // binding
            vk::DescriptorType::eUniformBuffer,   // Тип
            1,                                    // Количество
            vk::ShaderStageFlagBits::eFragment,   // Шейдер
            nullptr
        );
        
        vk::DescriptorSetLayoutCreateInfo createInfo(
            vk::DescriptorSetLayoutCreateFlags(),
            1, &binding
        );
        descriptorSetLayout = device.createDescriptorSetLayout(createInfo);
    }

    // ========================================================================
    // 8. ГРАФИЧЕСКИЙ ПАЙПЛАЙН
    // ========================================================================
    
    void initGraphicsPipeline() {
        std::cout << "Creating graphics pipeline...\n";
        
        if (vertShaderCode.empty() || fragShaderCode.empty()) {
            throw std::runtime_error("Shader code is empty!");
        }
        
        // Создаем модули шейдеров
        vk::ShaderModule vertModule = createShaderModule(vertShaderCode);
        vk::ShaderModule fragModule = createShaderModule(fragShaderCode);
        
        // Этап вершинного шейдера
        vk::PipelineShaderStageCreateInfo vertStage(
            vk::PipelineShaderStageCreateFlags(),
            vk::ShaderStageFlagBits::eVertex,
            vertModule,
            "main",  // Точка входа
            nullptr
        );
        
        // Этап фрагментного шейдера
        vk::PipelineShaderStageCreateInfo fragStage(
            vk::PipelineShaderStageCreateFlags(),
            vk::ShaderStageFlagBits::eFragment,
            fragModule,
            "main",
            nullptr
        );
        
        vk::PipelineShaderStageCreateInfo stages[] = {vertStage, fragStage};
        
        // Входные данные вершин
        vk::VertexInputBindingDescription binding(0, sizeof(Vertex), vk::VertexInputRate::eVertex);
        
        vk::VertexInputAttributeDescription attributes[] = {
            {0, 0, vk::Format::eR32G32Sfloat, offsetof(Vertex, pos)},  // Позиция
            {1, 0, vk::Format::eR32G32Sfloat, offsetof(Vertex, uv)}    // UV
        };
        
        vk::PipelineVertexInputStateCreateInfo vertexInput(
            vk::PipelineVertexInputStateCreateFlags(),
            1, &binding,
            2, attributes
        );
        
        // Сборка примитивов (треугольный фан)
        vk::PipelineInputAssemblyStateCreateInfo inputAssembly(
            vk::PipelineInputAssemblyStateCreateFlags(),
            vk::PrimitiveTopology::eTriangleStrip,
            VK_FALSE
        );
        
        // Вьюпорт (область отображения)
        vk::Viewport viewport(
            0, 0,
            static_cast<float>(swapchainExtent.width),
            static_cast<float>(swapchainExtent.height),
            0, 1
        );
        
        // Область обрезки
        vk::Rect2D scissor(vk::Offset2D(0,0), swapchainExtent);
        
        vk::PipelineViewportStateCreateInfo viewportState(
            vk::PipelineViewportStateCreateFlags(),
            1, &viewport,
            1, &scissor
        );
        
        // Растеризация
        vk::PipelineRasterizationStateCreateInfo rasterizer(
            vk::PipelineRasterizationStateCreateFlags(),
            VK_FALSE, VK_FALSE,
            vk::PolygonMode::eFill,       // Заливка
            vk::CullModeFlagBits::eNone,  // Без отсечения
            vk::FrontFace::eCounterClockwise,
            VK_FALSE, 0, 0, 0, 1
        );
        
        // Мультисэмплинг (отключен)
        vk::PipelineMultisampleStateCreateInfo multisample(
            vk::PipelineMultisampleStateCreateFlags(),
            vk::SampleCountFlagBits::e1,
            VK_FALSE, 1, nullptr, VK_FALSE, VK_FALSE
        );
        
        // Смешивание цветов (отключено)
        vk::PipelineColorBlendAttachmentState colorBlendAttachment(
            VK_FALSE,
            vk::BlendFactor::eZero, vk::BlendFactor::eZero, vk::BlendOp::eAdd,
            vk::BlendFactor::eZero, vk::BlendFactor::eZero, vk::BlendOp::eAdd,
            vk::ColorComponentFlagBits::eR | vk::ColorComponentFlagBits::eG |
            vk::ColorComponentFlagBits::eB | vk::ColorComponentFlagBits::eA
        );
        
        vk::PipelineColorBlendStateCreateInfo colorBlending(
            vk::PipelineColorBlendStateCreateFlags(),
            VK_FALSE, vk::LogicOp::eCopy,
            1, &colorBlendAttachment,
            std::array<float,4>{0,0,0,0}
        );
        
        // Макет пайплайна
        vk::PipelineLayoutCreateInfo layoutInfo(
            vk::PipelineLayoutCreateFlags(),
            1, &descriptorSetLayout
        );
        pipelineLayout = device.createPipelineLayout(layoutInfo);
        
        // Создаем пайплайн
        vk::GraphicsPipelineCreateInfo pipelineInfo(
            vk::PipelineCreateFlags(),
            2, stages,
            &vertexInput, &inputAssembly,
            nullptr, &viewportState,
            &rasterizer, &multisample,
            nullptr, &colorBlending,
            nullptr, pipelineLayout,
            renderPass, 0,
            nullptr, -1
        );
        
        auto result = device.createGraphicsPipeline(nullptr, pipelineInfo);
        if (result.result != vk::Result::eSuccess) {
            std::cerr << "Failed to create graphics pipeline!\n";
            std::cerr << "Error code: " << static_cast<int>(result.result) << "\n";
            throw std::runtime_error("Failed to create graphics pipeline!");
        }
        graphicsPipeline = result.value;
        
        // Удаляем модули (уже скопированы в пайплайн)
        device.destroy(vertModule);
        device.destroy(fragModule);
        
        std::cout << "Graphics pipeline created successfully!\n";
    }

    vk::ShaderModule createShaderModule(const std::vector<uint32_t>& code) {
        // Создаем модуль шейдера из SPIR-V
        vk::ShaderModuleCreateInfo createInfo(
            vk::ShaderModuleCreateFlags(),
            code.size() * sizeof(uint32_t),
            code.data()
        );
        return device.createShaderModule(createInfo);
    }

    // ========================================================================
    // 9. БУФЕРЫ КАДРОВ
    // ========================================================================
    
    void initFramebuffers() {
        framebuffers.resize(imageViews.size());
        for (size_t i = 0; i < imageViews.size(); i++) {
            vk::FramebufferCreateInfo createInfo(
                vk::FramebufferCreateFlags(),
                renderPass,
                1, &imageViews[i],
                swapchainExtent.width,
                swapchainExtent.height,
                1
            );
            framebuffers[i] = device.createFramebuffer(createInfo);
        }
    }

    // ========================================================================
    // 10. ПУЛ КОМАНД
    // ========================================================================
    
    void initCommandPool() {
        vk::CommandPoolCreateInfo createInfo(
            vk::CommandPoolCreateFlags(),
            0
        );
        commandPool = device.createCommandPool(createInfo);
    }

    // ========================================================================
    // 11. БУФЕРЫ КОМАНД
    // ========================================================================
    
    void initCommandBuffers() {
        commandBuffers.resize(Config::FRAMES_IN_FLIGHT);
        vk::CommandBufferAllocateInfo allocInfo(
            commandPool,
            vk::CommandBufferLevel::ePrimary,  // Основной буфер
            static_cast<uint32_t>(commandBuffers.size())
        );
        commandBuffers = device.allocateCommandBuffers(allocInfo);
    }

    // ========================================================================
    // 12. UNIFORM БУФЕРЫ
    // ========================================================================
    
    void initUniformBuffers() {
        size_t bufferSize = sizeof(UniformBufferObject);
        uniformBuffers.resize(Config::FRAMES_IN_FLIGHT);
        uniformBuffersMemory.resize(Config::FRAMES_IN_FLIGHT);
        uniformBuffersMapped.resize(Config::FRAMES_IN_FLIGHT);
        
        for (size_t i = 0; i < Config::FRAMES_IN_FLIGHT; i++) {
            // Создаем буфер
            vk::BufferCreateInfo bufferInfo(
                vk::BufferCreateFlags(),
                bufferSize,
                vk::BufferUsageFlagBits::eUniformBuffer,
                vk::SharingMode::eExclusive
            );
            uniformBuffers[i] = device.createBuffer(bufferInfo);
            
            // Выделяем память
            auto memReqs = device.getBufferMemoryRequirements(uniformBuffers[i]);
            vk::MemoryAllocateInfo allocInfo(
                memReqs.size,
                findMemoryType(memReqs.memoryTypeBits,
                    vk::MemoryPropertyFlagBits::eHostVisible |
                    vk::MemoryPropertyFlagBits::eHostCoherent)
            );
            uniformBuffersMemory[i] = device.allocateMemory(allocInfo);
            device.bindBufferMemory(uniformBuffers[i], uniformBuffersMemory[i], 0);
            
            // Отображаем память (делаем доступной из CPU)
            uniformBuffersMapped[i] = device.mapMemory(uniformBuffersMemory[i], 0, bufferSize);
        }
        
        std::cout << "Uniform buffer size: " << bufferSize << " bytes\n";
    }

    // ========================================================================
    // 13. НАБОРЫ ДЕСКРИПТОРОВ
    // ========================================================================
    
    void initDescriptorSets() {
        // Создаем пул дескрипторов
        vk::DescriptorPoolSize poolSize(vk::DescriptorType::eUniformBuffer, Config::FRAMES_IN_FLIGHT);
        vk::DescriptorPoolCreateInfo poolInfo(
            vk::DescriptorPoolCreateFlags(),
            Config::FRAMES_IN_FLIGHT,
            1, &poolSize
        );
        descriptorPool = device.createDescriptorPool(poolInfo);
        
        // Выделяем наборы дескрипторов
        std::vector<vk::DescriptorSetLayout> layouts(Config::FRAMES_IN_FLIGHT, descriptorSetLayout);
        vk::DescriptorSetAllocateInfo allocInfo(
            descriptorPool,
            static_cast<uint32_t>(layouts.size()),
            layouts.data()
        );
        descriptorSets = device.allocateDescriptorSets(allocInfo);
        
        // Привязываем буферы к дескрипторам
        for (size_t i = 0; i < Config::FRAMES_IN_FLIGHT; i++) {
            vk::DescriptorBufferInfo bufferInfo(uniformBuffers[i], 0, sizeof(UniformBufferObject));
            vk::WriteDescriptorSet write(
                descriptorSets[i],
                0, 0, 1,
                vk::DescriptorType::eUniformBuffer,
                nullptr, &bufferInfo
            );
            device.updateDescriptorSets(write, nullptr);
        }
    }

    // ========================================================================
    // 14. ОБЪЕКТЫ СИНХРОНИЗАЦИИ
    // ========================================================================
    
    void initSyncObjects() {
        imageAvailableSemaphores.resize(Config::FRAMES_IN_FLIGHT);
        renderFinishedSemaphores.resize(Config::FRAMES_IN_FLIGHT);
        inFlightFences.resize(Config::FRAMES_IN_FLIGHT);
        
        vk::FenceCreateInfo fenceInfo(vk::FenceCreateFlagBits::eSignaled);
        for (uint32_t i = 0; i < Config::FRAMES_IN_FLIGHT; i++) {
            // Семафоры для синхронизации GPU
            imageAvailableSemaphores[i] = device.createSemaphore(vk::SemaphoreCreateInfo());
            renderFinishedSemaphores[i] = device.createSemaphore(vk::SemaphoreCreateInfo());
            // Заборы для синхронизации CPU/GPU
            inFlightFences[i] = device.createFence(fenceInfo);
        }
    }

    // ========================================================================
    // 15. ПОИСК ТИПА ПАМЯТИ
    // ========================================================================
    
    uint32_t findMemoryType(uint32_t typeFilter, vk::MemoryPropertyFlags properties) {
        auto memProperties = physicalDevice.getMemoryProperties();
        for (uint32_t i = 0; i < memProperties.memoryTypeCount; i++) {
            if ((typeFilter & (1 << i)) && 
                (memProperties.memoryTypes[i].propertyFlags & properties)) {
                return i;
            }
        }
        throw std::runtime_error("Failed to find suitable memory type!");
    }

    // ========================================================================
    // 16. ОБНОВЛЕНИЕ UNIFORM БУФЕРА
    // ========================================================================
    
    void updateUniformBuffer() {
        static auto startTime = std::chrono::high_resolution_clock::now();
        auto currentTime = std::chrono::high_resolution_clock::now();
        float time = std::chrono::duration<float>(currentTime - startTime).count();
        
        // Заполняем структуру
        UniformBufferObject ubo{};
        ubo.x_start = xStart;
        ubo.x_end = xEnd;
        ubo.y_start = yStart;
        ubo.y_end = yEnd;
        ubo.max_iterations = Config::MAX_ITERATIONS;
        ubo.time = time;
        ubo.zoom = zoom;
        ubo.pan_x = panX;
        ubo.pan_y = panY;
        
        // Вывод для отладки (только первый раз)
        static bool first = true;
        if (first) {
            std::cout << "UBO values:\n";
            std::cout << "  x_start: " << ubo.x_start << "\n";
            std::cout << "  x_end: " << ubo.x_end << "\n";
            std::cout << "  y_start: " << ubo.y_start << "\n";
            std::cout << "  y_end: " << ubo.y_end << "\n";
            std::cout << "  max_iterations: " << ubo.max_iterations << "\n";
            std::cout << "  UBO size: " << sizeof(ubo) << " bytes\n";
            first = false;
        }
        
        // Копируем в отображенную память
        memcpy(uniformBuffersMapped[currentFrame], &ubo, sizeof(ubo));
    }

    // ========================================================================
    // 17. ЗАПИСЬ КОМАНДНОГО БУФЕРА
    // ========================================================================
    
    void recordCommandBuffer(vk::CommandBuffer cmd, uint32_t imageIndex) {
        // Начинаем запись
        cmd.begin(vk::CommandBufferBeginInfo());
        
        // Начинаем проход рендеринга
        vk::ClearValue clearColor(vk::ClearColorValue(std::array<float,4>{0.0f, 0.0f, 0.0f, 1.0f}));
        vk::RenderPassBeginInfo renderPassInfo(
            renderPass,
            framebuffers[imageIndex],
            vk::Rect2D(vk::Offset2D(0,0), swapchainExtent),
            1, &clearColor
        );
        cmd.beginRenderPass(renderPassInfo, vk::SubpassContents::eInline);
        
        // Привязываем пайплайн
        cmd.bindPipeline(vk::PipelineBindPoint::eGraphics, graphicsPipeline);
        
        // Привязываем вершинный буфер
        vk::DeviceSize offsets[] = {0};
        cmd.bindVertexBuffers(0, 1, &vertexBuffer, offsets);
        
        // Привязываем дескрипторы
        cmd.bindDescriptorSets(vk::PipelineBindPoint::eGraphics, pipelineLayout, 
                               0, 1, &descriptorSets[currentFrame], 0, nullptr);
        
        // Рисуем 4 вершины
        cmd.draw(4, 1, 0, 0);
        
        // Завершаем
        cmd.endRenderPass();
        cmd.end();
    }

    // ========================================================================
    // 18. РЕНДЕРИНГ КАДРА
    // ========================================================================
    
    void drawFrame() {
        try {
            // Ждем завершения предыдущего кадра
            if (device.waitForFences(inFlightFences[currentFrame], VK_TRUE, UINT64_MAX) != vk::Result::eSuccess) {
                throw std::runtime_error("Failed to wait for fences");
            }
            
            device.resetFences(inFlightFences[currentFrame]);
            
            // Захватываем изображение из цепочки обмена
            auto result = device.acquireNextImageKHR(swapchain, UINT64_MAX, 
                                                      imageAvailableSemaphores[currentFrame]);
            
            if (result.result == vk::Result::eErrorOutOfDateKHR) {
                recreateSwapchain();
                return;
            } else if (result.result != vk::Result::eSuccess && result.result != vk::Result::eSuboptimalKHR) {
                throw std::runtime_error("Failed to acquire swapchain image");
            }
            
            uint32_t imageIndex = result.value;
            
            // Обновляем uniform данные
            updateUniformBuffer();
            
            // Записываем команды
            commandBuffers[currentFrame].reset();
            recordCommandBuffer(commandBuffers[currentFrame], imageIndex);
            
            // Отправляем команды в очередь
            vk::PipelineStageFlags waitStage = vk::PipelineStageFlagBits::eColorAttachmentOutput;
            vk::SubmitInfo submitInfo(
                1, &imageAvailableSemaphores[currentFrame], &waitStage,
                1, &commandBuffers[currentFrame],
                1, &renderFinishedSemaphores[currentFrame]
            );
            
            auto queue = device.getQueue(0, 0);
            queue.submit(submitInfo, inFlightFences[currentFrame]);
            
            // Показываем изображение
            vk::PresentInfoKHR presentInfo(
                1, &renderFinishedSemaphores[currentFrame],
                1, &swapchain, &imageIndex
            );
            
            auto presentResult = queue.presentKHR(presentInfo);
            if (presentResult == vk::Result::eErrorOutOfDateKHR || 
                presentResult == vk::Result::eSuboptimalKHR || framebufferResized) {
                recreateSwapchain();
            } else if (presentResult != vk::Result::eSuccess) {
                throw std::runtime_error("Failed to present image");
            }
            
            // Переходим к следующему кадру
            currentFrame = (currentFrame + 1) % Config::FRAMES_IN_FLIGHT;
        } catch (const std::exception& e) {
            std::cerr << "Draw error: " << e.what() << "\n";
        }
    }

    // ========================================================================
    // 19. ОБРАБОТЧИКИ ВВОДА
    // ========================================================================
    
    void handleInput() {
        // Сброс вида по клавише R
        if (glfwGetKey(window, GLFW_KEY_R) == GLFW_PRESS) {
            xStart = -2.5f;
            xEnd = 1.5f;
            yStart = -1.5f;
            yEnd = 1.5f;
            zoom = 1.0f;
            panX = 0.0f;
            panY = 0.0f;
            needsUpdate = true;
        }
        
        // Выход по ESC
        if (glfwGetKey(window, GLFW_KEY_ESCAPE) == GLFW_PRESS) {
            glfwSetWindowShouldClose(window, true);
        }
    }

    // Колбэк скролла мыши - зум
    static void scrollCallback(GLFWwindow* window, double xoffset, double yoffset) {
        auto app = reinterpret_cast<MandelbrotApp*>(glfwGetWindowUserPointer(window));
        if (app) {
            // Увеличение/уменьшение
            float zoomFactor = 1.0f + yoffset * 0.1f;
            float centerX = (app->xStart + app->xEnd) / 2.0f;
            float centerY = (app->yStart + app->yEnd) / 2.0f;
            float halfWidth = (app->xEnd - app->xStart) / 2.0f / zoomFactor;
            float halfHeight = (app->yEnd - app->yStart) / 2.0f / zoomFactor;
            
            app->xStart = centerX - halfWidth;
            app->xEnd = centerX + halfWidth;
            app->yStart = centerY - halfHeight;
            app->yEnd = centerY + halfHeight;
            app->needsUpdate = true;
        }
    }

    // Колбэк кнопки мыши - начало/конец перетаскивания
    static void mouseButtonCallback(GLFWwindow* window, int button, int action, int mods) {
        auto app = reinterpret_cast<MandelbrotApp*>(glfwGetWindowUserPointer(window));
        if (app && button == GLFW_MOUSE_BUTTON_LEFT) {
            if (action == GLFW_PRESS) {
                app->mouseDragging = true;
                glfwGetCursorPos(window, &app->lastMouseX, &app->lastMouseY);
            } else if (action == GLFW_RELEASE) {
                app->mouseDragging = false;
            }
        }
    }

    // Колбэк движения мыши - перетаскивание
    static void cursorPosCallback(GLFWwindow* window, double xpos, double ypos) {
        auto app = reinterpret_cast<MandelbrotApp*>(glfwGetWindowUserPointer(window));
        if (app && app->mouseDragging) {
            double dx = xpos - app->lastMouseX;
            double dy = ypos - app->lastMouseY;
            
            // Смещаем область отображения
            float rangeX = app->xEnd - app->xStart;
            float rangeY = app->yEnd - app->yStart;
            
            int width, height;
            glfwGetWindowSize(window, &width, &height);
            
            app->xStart -= dx * rangeX / width;
            app->xEnd -= dx * rangeX / width;
            app->yStart += dy * rangeY / height;
            app->yEnd += dy * rangeY / height;
            
            app->lastMouseX = xpos;
            app->lastMouseY = ypos;
            app->needsUpdate = true;
        }
    }

    // ========================================================================
    // 20. ПЕРЕСОЗДАНИЕ ЦЕПОЧКИ ОБМЕНА
    // ========================================================================
    
    void recreateSwapchain() {
        std::cout << "\nRecreating swapchain...\n";
        device.waitIdle();  // Ждем завершения всех операций
        
        cleanupSwapchain();  // Удаляем старые ресурсы
        
        initSwapchain();     // Создаем новые
        initFramebuffers();
        std::cout << "Swapchain recreated successfully!\n";
    }

    // ========================================================================
    // 21. ОЧИСТКА РЕСУРСОВ
    // ========================================================================
    
    void cleanupSwapchain() {
        for (auto& fb : framebuffers) device.destroy(fb);
        for (auto& iv : imageViews) device.destroy(iv);
        device.destroy(swapchain);
    }

    void cleanup() {
        device.waitIdle();  // Ждем завершения всех операций GPU
        
        cleanupSwapchain();
        
        // Удаляем семафоры и заборы
        for (auto& sem : imageAvailableSemaphores) device.destroy(sem);
        for (auto& sem : renderFinishedSemaphores) device.destroy(sem);
        for (auto& fence : inFlightFences) device.destroy(fence);
        
        // Удаляем вершинный буфер
        device.destroy(vertexBuffer);
        device.freeMemory(vertexBufferMemory);
        
        // Удаляем uniform буферы
        for (auto& buf : uniformBuffers) device.destroy(buf);
        for (auto& mem : uniformBuffersMemory) device.freeMemory(mem);
        
        // Удаляем дескрипторы
        device.destroy(descriptorPool);
        device.destroy(descriptorSetLayout);
        
        // Удаляем команды
        device.destroy(commandPool);
        
        // Удаляем пайплайн
        device.destroy(graphicsPipeline);
        device.destroy(pipelineLayout);
        device.destroy(renderPass);
        
        // Удаляем устройство
        device.destroy();
        
        // Удаляем поверхность и экземпляр
        instance.destroy(surface);
        instance.destroy();
        
        // Закрываем окно
        glfwDestroyWindow(window);
        glfwTerminate();
    }

    // ========================================================================
    // 22. КОЛБЭК ИЗМЕНЕНИЯ РАЗМЕРА
    // ========================================================================
    
    static void framebufferResizeCallback(GLFWwindow* window, int width, int height) {
        auto app = reinterpret_cast<MandelbrotApp*>(glfwGetWindowUserPointer(window));
        if (app) app->framebufferResized = true;
    }
};

// ============================================================================
// 23. ТОЧКА ВХОДА
// ============================================================================

int main() {
    try {
        // Создаем приложение и запускаем
        MandelbrotApp app;
        app.run();
    } catch (const vk::SystemError& e) {
        // Ошибка Vulkan
        std::cerr << "\nVULKAN ERROR: " << e.what() << "\n";
        std::cerr << "Error code: " << e.code() << "\n";
        std::cerr << "\nPress Enter to exit...";
        std::cin.get();
        return 1;
    } catch (const std::exception& e) {
        // Другие ошибки
        std::cerr << "\nERROR: " << e.what() << "\n";
        std::cerr << "\nPress Enter to exit...";
        std::cin.get();
        return 1;
    }
    
    std::cout << "\nProgram completed successfully!\n";
    std::cout << "Press Enter to exit...";
    std::cin.get();
    return 0;
}
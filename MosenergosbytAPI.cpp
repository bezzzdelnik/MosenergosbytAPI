#include "MosenergosbytAPI.h"

MosenergosbytAPI::MosenergosbytAPI() {
  // Устанавливаем User-Agent для ESP32
  _http.setUserAgent("Mozilla/5.0 (ESP32) AppleWebKit/537.36");
  _http.setReuse(true);
  _http.setTimeout(10000);
}

MosenergosbytAPI::~MosenergosbytAPI() {
  _http.end();
}

// ==================== БАЗОВЫЕ МЕТОДЫ ====================

bool MosenergosbytAPI::login(const String& email, const String& password) {
  Serial.println("[API] Попытка авторизации...");
  
  // Формируем данные для входа
  String postData = "login=" + _urlEncode(email) +
                   "&psw=" + _urlEncode(password) +
                   "&vl_device_info=" + _urlEncode("{\"appver\":\"1.42.0\",\"type\":\"browser\",\"userAgent\":\"Mozilla/5.0 (ESP32)\"}");
  
  String url = _baseURL + "/gate_lkcomu?action=auth&query=login";
  
  _http.begin(url);
  _http.addHeader("Content-Type", "application/x-www-form-urlencoded");
  _http.addHeader("Origin", _baseURL);
  _http.addHeader("Accept", "application/json, */*");
  
  int httpCode = _http.POST(postData);
  
  if (httpCode == HTTP_CODE_OK) {
    String response = _http.getString();
    JsonDocument doc = _parseJSON(response, 1024);
    
    if (!doc["success"].isNull() && doc["success"] == true &&
        !doc["data"].isNull() && doc["data"].is<JsonArray>()) {
      
      JsonObject data = doc["data"][0];
      if (!data["kd_result"].isNull() && data["kd_result"] == 0) {
        _sessionId = data["session"].as<String>();
        Serial.println("[API] Авторизация успешна");
        Serial.println("[API] Session ID: " + _sessionId.substring(0, 10) + "...");
        _accountsCache.clear();
        return true;
      } else {
        String errorMsg = data["nm_result"].as<String>();
        Serial.println("[API] Ошибка авторизации: " + errorMsg);
      }
    }
  } else {
    Serial.printf("[API] HTTP ошибка: %d\n", httpCode);
  }
  
  _http.end();
  return false;
}

void MosenergosbytAPI::logout() {
  _sessionId = "";
  _accountsCache.clear();
  Serial.println("[API] Выход из системы");
}

// ==================== ОСНОВНОЙ ЗАПРОС ====================

String MosenergosbytAPI::_makeRequest(const String& action, const String& query,
                                     const String& params, bool useSession) {
  String url = _baseURL + "/gate_lkcomu?action=" + action + "&query=" + query;
  
  if (useSession && _sessionId.length() > 0) {
    url += "&session=" + _sessionId;
  }
  
  // Отладка: выводим URL и параметры
  Serial.printf("[API] Запрос: %s\n", url.c_str());
  if (params.length() > 0) {
    Serial.printf("[API] Параметры: %s\n", params.c_str());
  }
  
  _http.begin(url);
  _http.addHeader("Content-Type", "application/x-www-form-urlencoded");
  _http.addHeader("Origin", _baseURL);
  _http.addHeader("Accept", "application/json, */*");
  
  int httpCode = _http.POST(params);
  String response = "";
  
  if (httpCode == HTTP_CODE_OK) {
    response = _http.getString();
    Serial.printf("[API] Ответ получен, длина: %d\n", response.length());
    if (response.length() < 200) {
      Serial.printf("[API] Ответ: %s\n", response.c_str());
    }
  } else {
    Serial.printf("[API] Запрос не удался: %s %s, код: %d\n", 
                  action.c_str(), query.c_str(), httpCode);
  }
  
  _http.end();
  return response;
}

// ==================== РАБОТА СО СЧЕТАМИ ====================

std::vector<AccountInfo> MosenergosbytAPI::getAccountsInfo(bool forceRefresh) {
  // Проверяем кэш
  if (!forceRefresh && _accountsCache.find(_sessionId) != _accountsCache.end()) {
    return _accountsCache[_sessionId];
  }
  
  std::vector<AccountInfo> accounts;
  String response = _makeRequest("sql", "LSList");
  
  if (response.length() > 0) {
    JsonDocument doc = _parseJSON(response, 4096);
    
    if (!doc["success"].isNull() && doc["success"] == true &&
        !doc["data"].isNull() && doc["data"].is<JsonArray>()) {
      
      JsonArray data = doc["data"].as<JsonArray>();
      Serial.printf("[API] Найдено счетов: %d\n", data.size());
      
      for (JsonObject account : data) {
        AccountInfo acc;
        acc.number = account["nn_ls"].as<String>();
        acc.address = account["nm_street"].as<String>();
        acc.type = account["nm_type"].as<String>();
        acc.provider = account["nm_provider"].as<String>();
        acc.providerId = account["kd_provider"].as<int>();
        acc.serviceId = account["id_service"].as<String>();
        
        // Парсинг vl_provider - ВАЖНО: id_abonent должен быть числом, а не строкой
        String vl_provider = account["vl_provider"].as<String>();
        Serial.printf("[API] Счет %s: %s\n", acc.number.c_str(), acc.provider.c_str());
        
        if (vl_provider != "null" && vl_provider.length() > 0) {
          // Отладочный вывод
          size_t displayLength = vl_provider.length();
          if (displayLength > 80) displayLength = 80;
          Serial.printf("[API] vl_provider raw: %s\n", vl_provider.substring(0, displayLength).c_str());
          
          JsonDocument providerDoc = _parseJSON(vl_provider, 512);
          
          // Извлекаем значения как строки, но проверяем тип
          acc.id_kng = providerDoc["id_kng"].as<String>();
          acc.nm_abn = providerDoc["nm_abn"].as<String>();
          
          // КРИТИЧЕСКОЕ ИСПРАВЛЕНИЕ: Для id_abonent нужно сохранить числовое значение
          // Если поле существует и является числом, берем его как число
          if (!providerDoc["id_abonent"].isNull()) {
            if (providerDoc["id_abonent"].is<int>()) {
              acc.id_abonent = String(providerDoc["id_abonent"].as<int>());
            } else if (providerDoc["id_abonent"].is<String>()) {
              // Если пришло как строка, пытаемся преобразовать в число
              String strVal = providerDoc["id_abonent"].as<String>();
              acc.id_abonent = strVal; // Оставляем как есть для совместимости
            }
          } else {
            acc.id_abonent = "";
          }
          
          acc.hasMosenergoData = (acc.id_kng.length() > 0 && acc.id_kng != "null" && 
                                 acc.nm_abn.length() > 0 && acc.nm_abn != "null");
          acc.hasEircData = (acc.id_abonent.length() > 0 && acc.id_abonent != "null");
          
          Serial.printf("[API] Парсинг: id_kng='%s', id_abonent='%s'\n",
                       acc.id_kng.c_str(), acc.id_abonent.c_str());
        } else {
          Serial.println("[API] vl_provider пустой или равен 'null'");
          acc.id_kng = "";
          acc.nm_abn = "";
          acc.id_abonent = "";
          acc.hasMosenergoData = false;
          acc.hasEircData = false;
        }
        
        accounts.push_back(acc);
      }
      
      // Сохраняем в кэш
      _accountsCache[_sessionId] = accounts;
    } else {
      Serial.println("[API] Ошибка при получении списка счетов");
    }
  }
  
  return accounts;
}

AccountInfo MosenergosbytAPI::getAccountByNumber(const String& accountNumber) {
  std::vector<AccountInfo> accounts = getAccountsInfo();
  
  for (const AccountInfo& acc : accounts) {
    if (acc.number == accountNumber) {
      return acc;
    }
  }
  
  // Возвращаем пустой объект если не найден
  return AccountInfo();
}

// ==================== ПОЛУЧЕНИЕ ИНФОРМАЦИИ О СЧЕТЧИКАХ ====================

std::vector<MeterInfo> MosenergosbytAPI::getMeters(const String& accountNumber) {
  AccountInfo account = getAccountByNumber(accountNumber);
  
  if (account.number.length() == 0) {
    Serial.println("[API] Счет не найден: " + accountNumber);
    return std::vector<MeterInfo>();
  }
  
  if (account.providerId == 2) {
    return _getEircMeters(account);
  } else if (account.providerId == 1) {
    return _getMosenergoMeters(account);
  } else {
    Serial.println("[API] Неизвестный тип провайдера: " + String(account.providerId));
    return std::vector<MeterInfo>();
  }
}

std::vector<MeterInfo> MosenergosbytAPI::_getEircMeters(const AccountInfo& account) {
  std::vector<MeterInfo> meters;
  
  if (account.id_abonent.length() == 0 || account.id_abonent == "null") {
    Serial.println("[API] Нет ID абонента для ЕИРЦ");
    Serial.println("[API] Счёт: " + account.number + ", provider: " + account.provider);
    return meters;
  }
  
  Serial.println("[API] Запрос счетчиков для ЕИРЦ счёта: " + account.number);
  Serial.println("[API] ID абонента: " + account.id_abonent);
  
  // ИСПРАВЛЕННЫЙ ФОРМАТ ПАРАМЕТРОВ: id_abonent как число, без кавычек в JSON
  // Формат: {"id_abonent": 10309088}  (число, не строка)
  String params = "plugin=smorodinaTransProxy&proxyquery=AbonentEquipment&vl_provider={\"id_abonent\":" + account.id_abonent + "}";
  
  Serial.println("[API] Параметры запроса: " + params);
  
  String response = _makeRequest("sql", "smorodinaTransProxy", params);
  
  if (response.length() > 0) {
    JsonDocument doc = _parseJSON(response, 4096);
    
    if (!doc["success"].isNull()) {
      bool apiSuccess = doc["success"];
      Serial.printf("[API] success: %s\n", apiSuccess ? "true" : "false");
      
      if (!doc["err_text"].isNull()) {
        String errText = doc["err_text"].as<String>();
        Serial.println("[API] err_text: " + errText);
      }
      
      if (apiSuccess && !doc["data"].isNull() && doc["data"].is<JsonArray>()) {
        JsonArray data = doc["data"].as<JsonArray>();
        Serial.printf("[API] Найдено счетчиков ЕИРЦ: %d\n", data.size());
        
        for (JsonObject meter : data) {
          MeterInfo info;
          info.id = meter["id_counter"].as<String>();
          info.number = meter["nm_counter"].as<String>();
          if (info.number.length() == 0) {
            info.number = meter["nm_factory"].as<String>();
          }
          info.service = meter["nm_service"].as<String>();
          info.unit = meter["nm_measure_unit"].as<String>();
          info.lastReading = meter["vl_last_indication"].as<String>();
          info.lastReadingDate = meter["dt_last_indication"].as<String>();
          
          // Проверяем разные возможные форматы поля состояния
          if (!meter["pr_state"].isNull()) {
            if (meter["pr_state"].is<int>()) {
              info.isActive = meter["pr_state"].as<int>() == 1;
            } else if (meter["pr_state"].is<String>()) {
              info.isActive = meter["pr_state"].as<String>() == "1";
            }
          } else {
            info.isActive = true; // По умолчанию
          }
          
          info.providerType = "EIRC";
          info.accountNumber = account.number;
          
          meters.push_back(info);
          Serial.printf("  - Счетчик %s: %s (ID: %s)\n", 
                       info.number.c_str(), info.service.c_str(), info.id.c_str());
        }
      } else {
        if (!apiSuccess) {
          Serial.println("[API] API вернул success=false");
          if (!doc["err_id"].isNull()) {
            Serial.println("[API] err_id: " + doc["err_id"].as<String>());
          }
        }
      }
    }
  }
  
  return meters;
}

std::vector<MeterInfo> MosenergosbytAPI::_getMosenergoMeters(const AccountInfo& account) {
  std::vector<MeterInfo> meters;
  
  // Для Мосэнергосбыта создаем "виртуальный" счетчик
  if (account.hasMosenergoData) {
    MeterInfo info;
    info.id = account.serviceId;
    info.number = account.number;
    info.service = account.type;
    info.unit = "кВт·ч";
    info.providerType = "Mosenergosbyt";
    info.accountNumber = account.number;
    info.isActive = true;
    
    meters.push_back(info);
    Serial.println("[API] Создан виртуальный счетчик для Мосэнергосбыт");
  } else {
    Serial.println("[API] У счета Мосэнергосбыт нет данных для счетчика");
  }
  
  return meters;
}

// ==================== ПЕРЕДАЧА ПОКАЗАНИЙ ====================

ReadingResult MosenergosbytAPI::submitReading(const String& accountNumber,
                                             const String& meterNumber,
                                             float value,
                                             const String& date) {
  ReadingResult result;
  result.success = false;
  
  AccountInfo account = getAccountByNumber(accountNumber);
  if (account.number.length() == 0) {
    result.message = "Счет не найден: " + accountNumber;
    Serial.println("[API] " + result.message);
    return result;
  }
  
  if (account.providerId == 2) {
    // Для ЕИРЦ
    std::vector<MeterInfo> meters = getMeters(accountNumber);
    String meterId = "";
    
    // Ищем счетчик по номеру или ID
    for (const MeterInfo& meter : meters) {
      if (meter.number == meterNumber || meter.id == meterNumber) {
        meterId = meter.id;
        Serial.printf("[API] Найден счетчик: ID=%s, номер=%s\n", 
                     meter.id.c_str(), meter.number.c_str());
        break;
      }
    }
    
    if (meterId.length() == 0) {
      result.message = "Счетчик не найден: " + meterNumber;
      Serial.println("[API] " + result.message);
      Serial.println("[API] Доступные счетчики:");
      for (const MeterInfo& meter : meters) {
        Serial.printf("  - %s (ID: %s)\n", meter.number.c_str(), meter.id.c_str());
      }
      return result;
    }
    
    String dtIndication = date;
    if (dtIndication.length() == 0) {
      // Текущая дата в формате ISO
      char buffer[30];
      time_t now = time(nullptr);
      struct tm* timeinfo = localtime(&now);
      strftime(buffer, sizeof(buffer), "%Y-%m-%dT%H:%M:%S+03:00", timeinfo);
      dtIndication = String(buffer);
    }
    
    // ИСПРАВЛЕННЫЙ ФОРМАТ ПАРАМЕТРОВ для передачи показаний
    String params = "dt_indication=" + _urlEncode(dtIndication) +
                   "&id_counter=" + meterId +
                   "&id_counter_zn=1" +
                   "&id_source=15418" +
                   "&plugin=propagateMoeInd" +
                   "&pr_skip_anomaly=0" +
                   "&pr_skip_err=0" +
                   "&vl_indication=" + String(value, 3) +
                   "&vl_provider={\"id_abonent\":" + account.id_abonent + "}";
    
    Serial.println("[API] Передача показаний для счетчика: " + meterNumber);
    Serial.println("[API] Параметры: " + params);
    
    String response = _makeRequest("sql", "AbonentSaveIndication", params);
    
    if (response.length() > 0) {
      JsonDocument doc = _parseJSON(response, 1024);
      
      if (!doc["success"].isNull()) {
        result.success = doc["success"];
        
        if (result.success) {
          result.message = "Показания успешно переданы";
          Serial.println("[API] " + result.message);
        } else {
          result.message = "Ошибка при передаче показаний";
          if (!doc["err_text"].isNull()) {
            result.message += ": " + doc["err_text"].as<String>();
          }
          Serial.println("[API] " + result.message);
        }
        
        if (!doc["data"].isNull() && doc["data"].is<JsonArray>()) {
          JsonObject data = doc["data"][0];
          if (!data["nm_result"].isNull()) {
            Serial.println("[API] Результат: " + data["nm_result"].as<String>());
          }
        }
      }
    } else {
      result.message = "Пустой ответ от сервера";
      Serial.println("[API] " + result.message);
    }
  } else {
    result.message = "Используйте submitMosenergoReading() для Мосэнергосбыт";
    Serial.println("[API] " + result.message);
  }
  
  return result;
}

ReadingResult MosenergosbytAPI::submitMosenergoReading(const String& accountNumber,
                                                      const std::map<String, float>& readings,
                                                      const String& date) {
  ReadingResult result;
  result.success = false;
  result.message = "Метод в разработке для ESP32";
  Serial.println("[API] " + result.message);
  
  return result;
}

// ==================== ВСПОМОГАТЕЛЬНЫЕ МЕТОДЫ ====================

JsonDocument MosenergosbytAPI::_parseJSON(const String& response, size_t size) {
  JsonDocument doc;
  DeserializationError error = deserializeJson(doc, response);
  
  if (error) {
    Serial.print("[API] Ошибка парсинга JSON: ");
    Serial.println(error.c_str());
    if (response.length() > 0) {
      Serial.print("[API] Ответ (первые 200 символов): ");
      int displayLen = response.length();
      if (displayLen > 200) displayLen = 200;
      Serial.println(response.substring(0, displayLen));
    }
  }
  
  return doc;
}

String MosenergosbytAPI::_urlEncode(const String& str) {
  String encoded = "";
  char c;
  char code0;
  char code1;
  
  for (size_t i = 0; i < str.length(); i++) {
    c = str.charAt(i);
    if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
      encoded += c;
    } else if (c == ' ') {
      encoded += '+';
    } else {
      code1 = (c & 0xf) + '0';
      if ((c & 0xf) > 9) {
        code1 = (c & 0xf) - 10 + 'A';
      }
      c = (c >> 4) & 0xf;
      code0 = c + '0';
      if (c > 9) {
        code0 = c - 10 + 'A';
      }
      encoded += '%';
      encoded += code0;
      encoded += code1;
    }
  }
  
  return encoded;
}

std::vector<AccountInfo> MosenergosbytAPI::getAccountsByProvider(int providerId) {
  std::vector<AccountInfo> allAccounts = getAccountsInfo();
  std::vector<AccountInfo> filtered;
  
  for (const AccountInfo& acc : allAccounts) {
    if (acc.providerId == providerId) {
      filtered.push_back(acc);
    }
  }
  
  return filtered;
}
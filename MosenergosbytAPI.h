#ifndef MOSENERGOSBYTAPI_H
#define MOSENERGOSBYTAPI_H

#include <Arduino.h>
#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <WiFi.h>
#include <map>
#include <vector>

// Типы данных
struct MeterInfo {
  String id;
  String number;
  String service;
  String unit;
  String lastReading;
  String lastReadingDate;
  bool isActive;
  String providerType;
  String accountNumber;
};

struct AccountInfo {
  String number;
  String address;
  String type;
  String provider;
  int providerId;
  String serviceId;
  bool hasMosenergoData;
  bool hasEircData;
  String id_kng;
  String nm_abn;
  String id_abonent;
};

struct ReadingResult {
  bool success;
  String message;
  int errorCode;
};

class MosenergosbytAPI {
private:
  String _sessionId;
  String _baseURL = "https://my.mosenergosbyt.ru";
  std::map<String, std::vector<AccountInfo>> _accountsCache;
  HTTPClient _http;
  
  // Парсинг JSON ответов с учетом ограниченной памяти
  JsonDocument _parseJSON(const String& response, size_t size = 2048);
  String _urlEncode(const String& str);
  String _makeRequest(const String& action, const String& query, 
                      const String& params = "", bool useSession = true);
  
  // Вспомогательные методы для разных провайдеров
  std::vector<MeterInfo> _getEircMeters(const AccountInfo& account);
  std::vector<MeterInfo> _getMosenergoMeters(const AccountInfo& account);
  
public:
  MosenergosbytAPI();
  ~MosenergosbytAPI();
  
  // Основные методы
  bool login(const String& email, const String& password);
  void logout();
  bool isLoggedIn() { return _sessionId.length() > 0; }
  
  // Работа со счетами
  std::vector<AccountInfo> getAccountsInfo(bool forceRefresh = false);
  AccountInfo getAccountByNumber(const String& accountNumber);
  
  // Получение информации о счетчиках
  std::vector<MeterInfo> getMeters(const String& accountNumber);
  
  // Передача показаний
  ReadingResult submitReading(const String& accountNumber, 
                              const String& meterNumber, 
                              float value,
                              const String& date = "");
  
  ReadingResult submitMosenergoReading(const String& accountNumber,
                                      const std::map<String, float>& readings,
                                      const String& date = "");
  
  // Утилиты
  std::vector<AccountInfo> getAccountsByProvider(int providerId);
  void clearCache() { _accountsCache.clear(); }
  
  // Настройки
  void setBaseURL(const String& url) { _baseURL = url; }
  String getBaseURL() { return _baseURL; }  // Добавляем геттер
  String getSessionId() { return _sessionId; }
};

#endif
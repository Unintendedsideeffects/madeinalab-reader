"""
PlatformIO pre-build script: build a patched copy of Arduino-ESP32 WebServer/src/Parsing.cpp.

Why this exists
---------------
Arduino-ESP32 WebServer's stock _parseForm() assumes a multipart/form-data file part has at
most two headers (Content-Disposition and an optional Content-Type), then skips exactly one
line ("//skip next line"). Any RFC 7578 client that emits a third part header -- notably
OkHttp MultipartBody, which always writes a part-level Content-Length header when the body
length is known -- causes Parsing.cpp to consume Content-Length as the blank separator and
leave the real "\r\n" (0x0D 0x0A) in the body stream. Every uploaded binary file is then
prefixed with 0x0D 0x0A (e.g., ESP32 firmware images start with 0x0D instead of 0xE9).

How it works
------------
Uses PlatformIO's AddBuildMiddleware hook to redirect compilation of WebServer/src/Parsing.cpp
to a patched copy inside $BUILD_DIR/patched_framework/WebServer/Parsing.cpp that delegates
boundary extraction, arbitrary-order part-header parsing, and streaming binary body parsing
to include/network/MultipartFormParser.h (shared directly with the host C++ test suite).
The shared ~/.platformio framework package is never modified on disk.
"""

Import("env")  # noqa: F821
import os

_PATCH_MARKER = "network/MultipartFormParser.h"


def transform_parsing_cpp(content: str) -> str:
    """Apply the multipart parser fix to stock Arduino-ESP32 WebServer/src/Parsing.cpp."""
    if _PATCH_MARKER in content:
        return content

    # 1. Include the shared MultipartFormParser header and task WDT header.
    old_includes = '#include "detail/mimetable.h"'
    new_includes = (
        '#include "detail/mimetable.h"\n'
        '#include <esp_task_wdt.h>\n'
        '#include <string>\n'
        '#include "network/MultipartFormParser.h"'
    )
    if old_includes not in content:
        raise RuntimeError("patch_webserver_parsing: include anchor not found in Parsing.cpp")
    content = content.replace(old_includes, new_includes, 1)

    # 2. Extract multipart boundary robustly (handles quotes and extra parameters).
    old_boundary = (
        '        } else if (headerValue.startsWith(F("multipart/"))){\n'
        '          boundaryStr = headerValue.substring(headerValue.indexOf(\'=\') + 1);\n'
        '          boundaryStr.replace("\\"","");\n'
        '          isForm = true;\n'
        '        }'
    )
    new_boundary = (
        '        } else if (headerValue.startsWith(F("multipart/"))){\n'
        '          char parsedBoundary[network::multipart::kMaxBoundaryLen + 1];\n'
        '          size_t parsedBoundaryLen = 0;\n'
        '          if (!network::multipart::extractBoundary(headerValue.c_str(), headerValue.length(),\n'
        '                                                   parsedBoundary, sizeof(parsedBoundary),\n'
        '                                                   parsedBoundaryLen)) {\n'
        '            log_e("Invalid multipart boundary header: %s", headerValue.c_str());\n'
        '            return false;\n'
        '          }\n'
        '          boundaryStr = String(parsedBoundary);\n'
        '          isForm = true;\n'
        '        }'
    )
    if old_boundary not in content:
        raise RuntimeError("patch_webserver_parsing: boundary extraction anchor not found in Parsing.cpp")
    content = content.replace(old_boundary, new_boundary, 1)

    # 3. Bound stall waits in _uploadReadByte and add EOF-aware multipart line reader.
    old_read_byte = (
        'int WebServer::_uploadReadByte(WiFiClient& client) {\n'
        '  int res = client.read();\n'
        '\n'
        '  if (res < 0) {\n'
        '    while(!client.available() && client.connected())\n'
        '      delay(2);\n'
        '\n'
        '    res = client.read();\n'
        '  }\n'
        '\n'
        '  return res;\n'
        '}'
    )
    new_read_byte = (
        'namespace {\n'
        '\n'
        'constexpr uint32_t kMultipartReadTimeoutMs = 30000;\n'
        'constexpr size_t kMultipartMaxHeaderLineBytes = 1024;\n'
        '\n'
        'int readMultipartByteWithTimeout(WiFiClient& client, const uint32_t timeoutMs) {\n'
        '  int res = client.read();\n'
        '  if (res >= 0) {\n'
        '    return res;\n'
        '  }\n'
        '  const uint32_t startMs = millis();\n'
        '  while (!client.available() && client.connected()) {\n'
        '    esp_task_wdt_reset();\n'
        '    if (static_cast<uint32_t>(millis() - startMs) >= timeoutMs) {\n'
        '      return -1;\n'
        '    }\n'
        '    delay(2);\n'
        '  }\n'
        '  return client.read();\n'
        '}\n'
        '\n'
        'bool readMultipartLine(WiFiClient& client, std::string& out, const uint32_t timeoutMs) {\n'
        '  out.clear();\n'
        '  while (out.size() <= kMultipartMaxHeaderLineBytes) {\n'
        '    const int c = readMultipartByteWithTimeout(client, timeoutMs);\n'
        '    if (c < 0) {\n'
        '      return false;\n'
        '    }\n'
        '    if (c == \'\\r\') {\n'
        '      const int next = readMultipartByteWithTimeout(client, timeoutMs);\n'
        '      return next == \'\\n\';\n'
        '    }\n'
        '    if (c == \'\\n\') {\n'
        '      return true;\n'
        '    }\n'
        '    out.push_back(static_cast<char>(c));\n'
        '  }\n'
        '  return false;\n'
        '}\n'
        '\n'
        '}  // namespace\n'
        '\n'
        'int WebServer::_uploadReadByte(WiFiClient& client) {\n'
        '  return readMultipartByteWithTimeout(client, kMultipartReadTimeoutMs);\n'
        '}'
    )
    if old_read_byte not in content:
        raise RuntimeError("patch_webserver_parsing: _uploadReadByte anchor not found in Parsing.cpp")
    content = content.replace(old_read_byte, new_read_byte, 1)

    # 4. Replace _parseForm with full RFC 7578 header-loop and binary-safe body streaming.
    form_start = "bool WebServer::_parseForm(WiFiClient& client, String boundary, uint32_t len){"
    form_end = "  log_e(\"Error: line: %s\", line.c_str());\n  return false;\n}"
    start_idx = content.find(form_start)
    end_idx = content.find(form_end, start_idx if start_idx >= 0 else 0)
    if start_idx < 0 or end_idx < 0:
        raise RuntimeError("patch_webserver_parsing: _parseForm anchor not found in Parsing.cpp")
    end_idx += len(form_end)

    new_parse_form = """bool WebServer::_parseForm(WiFiClient& client, String boundary, uint32_t len){
  (void) len;
  log_v("Parse Form: Boundary: %s Length: %d", boundary.c_str(), len);
  std::string line;
  int retry = 0;
  do {
    if (!readMultipartLine(client, line, HTTP_MAX_POST_WAIT)) {
      log_e("EOF while reading initial multipart boundary");
      return false;
    }
    ++retry;
  } while (line.empty() && retry < 3);

  const std::string expectedBoundary = std::string("--") + boundary.c_str();
  const std::string closingBoundary = expectedBoundary + "--";
  if (line == expectedBoundary) {
    if (_postArgs) delete[] _postArgs;
    _postArgs = new RequestArgument[WEBSERVER_MAX_POST_ARGS];
    _postArgsLen = 0;
    while (true) {
      network::multipart::PartHeaders partHeaders;
      const auto headerStatus = network::multipart::parsePartHeaders(
          [&](std::string& headerLine) { return readMultipartLine(client, headerLine, HTTP_MAX_POST_WAIT); },
          partHeaders);
      if (headerStatus != network::multipart::HeaderParseStatus::Ok) {
        log_e("Malformed multipart part headers (status=%d)", static_cast<int>(headerStatus));
        return false;
      }

      String argName(partHeaders.name.c_str());
      String argType(partHeaders.contentType.c_str());
      String argFilename(partHeaders.filename.c_str());
      if (partHeaders.isFile && argFilename == F("blob") && hasArg(FPSTR(filename))) {
        argFilename = arg(FPSTR(filename));
      }

      if (!partHeaders.isFile) {
        String argValue;
        std::string valueLine;
        while (true) {
          if (!readMultipartLine(client, valueLine, HTTP_MAX_POST_WAIT)) {
            return false;
          }
          if (valueLine.compare(0, expectedBoundary.size(), expectedBoundary) == 0) {
            break;
          }
          if (argValue.length() > 0) argValue += "\\n";
          argValue += valueLine.c_str();
        }
        if (_postArgsLen >= WEBSERVER_MAX_POST_ARGS) {
          log_e("Too many PostArgs (max: %d) in request.", WEBSERVER_MAX_POST_ARGS);
          return false;
        }
        RequestArgument& arg = _postArgs[_postArgsLen++];
        arg.key = argName;
        arg.value = argValue;
        if (valueLine == closingBoundary) {
          log_v("Done Parsing POST");
          break;
        }
      } else {
        _currentUpload.reset(new HTTPUpload());
        _currentUpload->status = UPLOAD_FILE_START;
        _currentUpload->name = argName;
        _currentUpload->filename = argFilename;
        _currentUpload->type = argType;
        _currentUpload->totalSize = 0;
        _currentUpload->currentSize = 0;
        log_v("Start File: %s Type: %s", _currentUpload->filename.c_str(), _currentUpload->type.c_str());
        if (_currentHandler && _currentHandler->canUpload(_currentUri))
          _currentHandler->upload(*this, _currentUri, *_currentUpload);
        _currentUpload->status = UPLOAD_FILE_WRITE;

        uint64_t bytesWritten = 0;
        const auto bodyStatus = network::multipart::streamFilePartBody(
            [&]() { return _uploadReadByte(client); },
            [&](const uint8_t b) { _uploadWriteByte(b); },
            [&](std::string& trailerLine) { return readMultipartLine(client, trailerLine, HTTP_MAX_POST_WAIT); },
            boundary.c_str(), boundary.length(), partHeaders.hasContentLength, partHeaders.contentLength,
            bytesWritten);
        if (bodyStatus == network::multipart::BodyStreamStatus::Aborted ||
            bodyStatus == network::multipart::BodyStreamStatus::SizeMismatch) {
          log_e("Multipart upload failed (status=%d, written=%llu, declared=%llu)",
                static_cast<int>(bodyStatus), static_cast<unsigned long long>(bytesWritten),
                static_cast<unsigned long long>(partHeaders.contentLength));
          return _parseFormUploadAborted();
        }

        if (_currentUpload->currentSize > 0 && _currentHandler && _currentHandler->canUpload(_currentUri))
          _currentHandler->upload(*this, _currentUri, *_currentUpload);
        _currentUpload->totalSize += _currentUpload->currentSize;
        _currentUpload->status = UPLOAD_FILE_END;
        if (_currentHandler && _currentHandler->canUpload(_currentUri))
          _currentHandler->upload(*this, _currentUri, *_currentUpload);
        log_v("End File: %s Type: %s Size: %d", _currentUpload->filename.c_str(), _currentUpload->type.c_str(),
              (int)_currentUpload->totalSize);
        if (bodyStatus == network::multipart::BodyStreamStatus::Done) {
          log_v("Done Parsing POST");
          break;
        }
        continue;
      }
    }

    int iarg;
    int totalArgs = ((WEBSERVER_MAX_POST_ARGS - _postArgsLen) < _currentArgCount)
                        ? (WEBSERVER_MAX_POST_ARGS - _postArgsLen)
                        : _currentArgCount;
    for (iarg = 0; iarg < totalArgs; iarg++) {
      RequestArgument& arg = _postArgs[_postArgsLen++];
      arg.key = _currentArgs[iarg].key;
      arg.value = _currentArgs[iarg].value;
    }
    if (_currentArgs) delete[] _currentArgs;
    _currentArgs = new RequestArgument[_postArgsLen];
    for (iarg = 0; iarg < _postArgsLen; iarg++) {
      RequestArgument& arg = _currentArgs[iarg];
      arg.key = _postArgs[iarg].key;
      arg.value = _postArgs[iarg].value;
    }
    _currentArgCount = iarg;
    if (_postArgs) {
      delete[] _postArgs;
      _postArgs = nullptr;
      _postArgsLen = 0;
    }
    return true;
  }
  log_e("Error: line: %s", line.c_str());
  return false;
}"""

    content = content[:start_idx] + new_parse_form + content[end_idx:]
    return content


def _patch_parsing_node(build_env, node):
    src_path = node.srcnode().get_abspath()
    with open(src_path, "r", encoding="utf-8") as f:
        original = f.read()

    patched = transform_parsing_cpp(original)
    out_dir = os.path.join(build_env.subst("$BUILD_DIR"), "patched_framework", "WebServer")
    os.makedirs(out_dir, exist_ok=True)
    out_path = os.path.join(out_dir, "Parsing.cpp")

    existing = None
    if os.path.isfile(out_path):
        with open(out_path, "r", encoding="utf-8") as f:
            existing = f.read()
    if existing != patched:
        with open(out_path, "w", encoding="utf-8") as f:
            f.write(patched)
        print("patch_webserver_parsing: generated patched %s" % out_path)

    return build_env.Object(os.path.join(out_dir, "Parsing.cpp.o"), build_env.File(out_path))


env.AddBuildMiddleware(_patch_parsing_node, "*/WebServer/src/Parsing.cpp")

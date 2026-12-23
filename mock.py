from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
class Handler(BaseHTTPRequestHandler):
    def do_GET(self):
        if self.path == '/api/status':
            body = {"status":"ok","version":"mock","models_loaded":1,"models_loading":0,"loaded_models":["Mock-Qwen4-35B"],"active_requests":2,"waiting_requests":0,"uptime_seconds":100,"total_prompt_tokens":22000,"total_cached_tokens":16500,"model_memory_used":30*1024**3,"model_memory_max":60*1024**3,"avg_prefill_tps":2250,"avg_generation_tps":115}
        elif self.path == '/admin/api/activity':
            body = {"active_models":{"total_active_requests":2,"total_waiting_requests":0,"models":[{"id":"Mock-Qwen4-35B","active_requests":2,"prefilling":[{"request_id":"a","total":22000,"processed":17000,"cached_tokens":11000,"speed":2800,"elapsed":0.2,"eta":1.8}],"generating":[{"request_id":"b","generated_tokens":87,"tokens_per_second":120,"elapsed_seconds":2,"prompt_tokens":1200}]}]}}
        else:
            self.send_error(404); return
        data = json.dumps(body).encode()
        self.send_response(200); self.send_header("Content-Type","application/json"); self.send_header("Content-Length",str(len(data))); self.end_headers(); self.wfile.write(data)
ThreadingHTTPServer(("127.0.0.1",18765),Handler).serve_forever()

// Default MCP runtime settings
pub const DEFAULT_MCP_TOOL_CALL_TIMEOUT_SECS: u64 = 30;

/// Per-tool-result character cap applied before the result enters conversation
/// history. A single unbounded result (a full browser page snapshot, say) can
/// otherwise consume the whole model context. Roughly 12k tokens at ~3.5
/// chars/token: large enough for a real page, small enough to leave room for
/// the conversation. `0` disables the cap.
pub const DEFAULT_MCP_MAX_TOOL_OUTPUT_CHARS: u64 = 40_000;

// Browser MCP teardown: how long to wait for the port to free, and the poll cadence.
pub const MCP_PORT_FREE_TIMEOUT: std::time::Duration = std::time::Duration::from_millis(2000);
pub const MCP_PORT_POLL_INTERVAL: std::time::Duration = std::time::Duration::from_millis(50);
pub const DEFAULT_MCP_BASE_RESTART_DELAY_MS: u64 = 1000; // Start with 1 second
pub const DEFAULT_MCP_MAX_RESTART_DELAY_MS: u64 = 30000; // Cap at 30 seconds
pub const DEFAULT_MCP_BACKOFF_MULTIPLIER: f64 = 2.0; // Double the delay each time

pub const DEFAULT_MCP_CONFIG: &str = r#"{
  "mcpServers": {
    "playwright": {
      "command": "npx",
      "args": ["-y", "@playwright/mcp@latest", "--extension"],
      "env": {},
      "active": false,
      "official": true
    },
    "browsermcp": {
      "command": "npx",
      "args": ["@browsermcp/mcp"],
      "env": {},
      "active": false
    },
    "fetch": {
      "command": "uvx",
      "args": ["mcp-server-fetch"],
      "env": {},
      "active": false
    },
    "serper": {
      "command": "npx",
      "args": ["-y", "serper-search-scrape-mcp-server"],
      "env": { "SERPER_API_KEY": "YOUR_SERPER_API_KEY_HERE" },
      "active": false
    },
    "filesystem": {
      "command": "npx",
      "args": [
        "-y",
        "@modelcontextprotocol/server-filesystem",
        "/path/to/other/allowed/dir"
      ],
      "env": {},
      "active": false
    },
    "sequential-thinking": {
      "command": "npx",
      "args": ["-y", "@modelcontextprotocol/server-sequential-thinking"],
      "env": {},
      "active": false
    }
  },
  "mcpSettings": {
    "toolCallTimeoutSeconds": 30,
    "baseRestartDelayMs": 1000,
    "maxRestartDelayMs": 30000,
    "backoffMultiplier": 2.0,
    "enableSmartToolRouting": true,
    "useLightweightRouterModel": false,
    "routerModelProvider": "",
    "routerModelId": "",
    "maxToolOutputChars": 40000
  }
}"#;

pub const PLAYWRIGHT_MCP_NAME: &str = "playwright";

/// Preserve the user's existing Playwright config (including local credentials).
/// Remove only the retired Jan browser preset, never unrelated MCP servers.
pub fn migrate_browser_preset(servers: &mut serde_json::Map<String, serde_json::Value>) -> bool {
    let mut changed = servers.remove("Jan Browser MCP").is_some();
    if !servers.contains_key(PLAYWRIGHT_MCP_NAME) {
        servers.insert(PLAYWRIGHT_MCP_NAME.into(), serde_json::json!({
            "command": "npx",
            "args": ["-y", "@playwright/mcp@latest", "--extension"],
            "env": {},
            "active": false,
            "official": true
        }));
        changed = true;
    } else if let Some(config) = servers.get_mut(PLAYWRIGHT_MCP_NAME).and_then(|v| v.as_object_mut()) {
        if config.get("official") != Some(&serde_json::Value::Bool(true)) {
            config.insert("official".into(), serde_json::Value::Bool(true));
            changed = true;
        }
    }
    changed
}

#[cfg(test)]
mod browser_preset_tests {
    use super::*;
    use serde_json::json;

    #[test]
    fn migration_preserves_existing_playwright_and_is_idempotent() {
        let mut value = json!({
            "Jan Browser MCP": {"active": true},
            "playwright": {"command": "npx", "args": ["@playwright/mcp@latest", "--extension"],
                "env": {"PLAYWRIGHT_MCP_EXTENSION_TOKEN": "test-placeholder"}, "active": true},
            "custom": {"active": true}
        });
        let servers = value.as_object_mut().unwrap();
        let mut expected = servers["playwright"].clone();
        expected["official"] = json!(true);
        assert!(migrate_browser_preset(servers));
        assert!(!servers.contains_key("Jan Browser MCP"));
        assert_eq!(servers["playwright"], expected);
        assert_eq!(servers["custom"], json!({"active": true}));
        assert!(!migrate_browser_preset(servers));
    }

    #[test]
    fn new_default_is_inactive_without_credentials() {
        let mut servers = serde_json::Map::new();
        assert!(migrate_browser_preset(&mut servers));
        let config: serde_json::Value = serde_json::from_str(DEFAULT_MCP_CONFIG).unwrap();
        assert_eq!(servers["playwright"], config["mcpServers"]["playwright"]);
        assert_eq!(servers["playwright"]["active"], false);
        assert_eq!(servers["playwright"]["env"], json!({}));
    }
}

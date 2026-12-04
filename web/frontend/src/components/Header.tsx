import { KeyRound, Moon, ShieldCheck, Sun } from 'lucide-react';
import { useState } from 'react';
import type { HealthResponse } from '../types/api';
import { getStoredApiKey, setStoredApiKey } from '../api/client';

export type ActiveRoute = 'workspace' | 'results' | 'history' | 'benchmark';

interface HeaderProps {
  activeRoute: ActiveRoute;
  hasActiveResult: boolean;
  onNavigate: (route: ActiveRoute) => void;
  theme: 'dark' | 'light';
  onToggleTheme: () => void;
  health: HealthResponse | null;
}

export function Header({
  activeRoute,
  hasActiveResult,
  onNavigate,
  theme,
  onToggleTheme,
  health,
}: HeaderProps) {
  const [showKeyInput, setShowKeyInput] = useState(false);
  const [apiKeyDraft, setApiKeyDraft] = useState(() => getStoredApiKey());

  const engineOk = Boolean(health?.engine?.available && health?.database?.status === 'ok');

  return (
    <header className="app-header">
      <div className="app-header-inner">
        <button
          type="button"
          className="brand"
          onClick={() => onNavigate('workspace')}
          aria-label="EchoTrace Home"
        >
          <span className="brand-mark">
            <ShieldCheck size={18} />
          </span>
          <span>
            <span className="brand-title">EchoTrace</span>
            <span className="brand-sub" style={{ display: 'block' }}>
              Code Clone &amp; Provenance Platform
            </span>
          </span>
        </button>

        <nav className="nav-bar" aria-label="Primary navigation">
          <button
            type="button"
            className={`nav-btn ${activeRoute === 'workspace' ? 'active' : ''}`}
            onClick={() => onNavigate('workspace')}
          >
            Workspace
          </button>
          <button
            type="button"
            className={`nav-btn ${activeRoute === 'results' ? 'active' : ''}`}
            disabled={!hasActiveResult}
            onClick={() => onNavigate('results')}
          >
            Active Analysis
          </button>
          <button
            type="button"
            className={`nav-btn ${activeRoute === 'history' ? 'active' : ''}`}
            onClick={() => onNavigate('history')}
          >
            History
          </button>
          <button
            type="button"
            className={`nav-btn ${activeRoute === 'benchmark' ? 'active' : ''}`}
            onClick={() => onNavigate('benchmark')}
          >
            Benchmark Lab
          </button>
        </nav>

        <div className="header-tools">
          <div
            className="status-pill"
            title={
              health
                ? `${health.engine.version || 'Engine'} | ${health.engine.parser || 'Tree-sitter'}`
                : 'Checking engine status'
            }
          >
            <span className={`status-dot ${engineOk ? '' : 'degraded'}`} />
            <span>
              {!health
                ? 'Connecting...'
                : engineOk
                  ? `Engine Ready (${health.engine.version || '2.0.0'})`
                  : 'Engine Unavailable'}
            </span>
          </div>

          <button
            type="button"
            className="btn btn-sm"
            onClick={() => setShowKeyInput((v) => !v)}
            title="Configure optional X-API-Key header"
            aria-label="API Key settings"
          >
            <KeyRound size={14} />
          </button>

          <button
            type="button"
            className="btn btn-sm"
            onClick={onToggleTheme}
            aria-label={`Switch to ${theme === 'dark' ? 'light' : 'dark'} theme`}
            title={`Switch to ${theme === 'dark' ? 'light' : 'dark'} theme`}
          >
            {theme === 'dark' ? <Sun size={14} /> : <Moon size={14} />}
            <span>{theme === 'dark' ? 'Light' : 'Dark'}</span>
          </button>
        </div>
      </div>

      {showKeyInput && (
        <div
          style={{
            borderTop: '1px solid var(--border)',
            background: 'var(--bg-subtle)',
            padding: '10px 24px',
          }}
        >
          <div
            style={{
              maxWidth: '1380px',
              margin: '0 auto',
              display: 'flex',
              alignItems: 'center',
              gap: '10px',
              flexWrap: 'wrap',
            }}
          >
            <label htmlFor="echotrace-api-key" className="field-label">
              Optional API Key (stored in sessionStorage only):
            </label>
            <input
              id="echotrace-api-key"
              type="password"
              className="input"
              style={{ maxWidth: '280px' }}
              value={apiKeyDraft}
              placeholder="Leave empty if server auth is off"
              onChange={(e) => setApiKeyDraft(e.target.value)}
            />
            <button
              type="button"
              className="btn btn-sm btn-primary"
              onClick={() => {
                setStoredApiKey(apiKeyDraft);
                setShowKeyInput(false);
              }}
            >
              Save
            </button>
          </div>
        </div>
      )}
    </header>
  );
}

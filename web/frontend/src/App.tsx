import { Component, useEffect, useState, type ReactNode } from 'react';
import { getHealth } from './api/client';
import { Header, type ActiveRoute } from './components/Header';
import { BenchmarkPage } from './pages/BenchmarkPage';
import { HistoryPage } from './pages/HistoryPage';
import { ResultsPage } from './pages/ResultsPage';
import { WorkspacePage } from './pages/WorkspacePage';
import type { HealthResponse } from './types/api';

class AppErrorBoundary extends Component<
  { children: ReactNode },
  { hasError: boolean; message: string }
> {
  constructor(props: { children: ReactNode }) {
    super(props);
    this.state = { hasError: false, message: '' };
  }

  static getDerivedStateFromError(error: Error) {
    return { hasError: true, message: error.message || 'Unexpected rendering error' };
  }

  render() {
    if (this.state.hasError) {
      return (
        <div className="app-main">
          <div className="alert alert-error">
            <strong>Application Error:</strong> {this.state.message}
          </div>
        </div>
      );
    }
    return this.props.children;
  }
}

export function App() {
  const [route, setRoute] = useState<ActiveRoute>('workspace');
  const [activeJobId, setActiveJobId] = useState<string | null>(null);
  const [health, setHealth] = useState<HealthResponse | null>(null);
  const [theme, setTheme] = useState<'dark' | 'light'>(() => {
    try {
      const saved = window.localStorage.getItem('echotrace_theme');
      return saved === 'light' ? 'light' : 'dark';
    } catch {
      return 'dark';
    }
  });

  useEffect(() => {
    document.documentElement.setAttribute('data-theme', theme);
    try {
      window.localStorage.setItem('echotrace_theme', theme);
    } catch {
      // Ignore storage error.
    }
  }, [theme]);

  useEffect(() => {
    let active = true;
    const refreshHealth = (signal?: AbortSignal) => {
      getHealth(signal)
        .then((res) => {
          if (active) setHealth(res);
        })
        .catch(() => {
          if (active) setHealth(null);
        });
    };

    const controller = new AbortController();
    refreshHealth(controller.signal);
    const intervalId = window.setInterval(() => {
      refreshHealth();
    }, 30_000);

    return () => {
      active = false;
      controller.abort();
      window.clearInterval(intervalId);
    };
  }, [route]);

  const handleOpenJob = (jobId: string) => {
    setActiveJobId(jobId);
    setRoute('results');
  };

  return (
    <div className="app-shell">
      <Header
        activeRoute={route}
        hasActiveResult={Boolean(activeJobId)}
        onNavigate={setRoute}
        theme={theme}
        onToggleTheme={() => setTheme((t) => (t === 'dark' ? 'light' : 'dark'))}
        health={health}
      />

      <main className="app-main">
        <AppErrorBoundary>
          {route === 'workspace' && <WorkspacePage onJobStarted={handleOpenJob} />}
          {route === 'results' && activeJobId && (
            <ResultsPage
              jobId={activeJobId}
              theme={theme}
              onOpenHistory={() => setRoute('history')}
              onDeleted={() => {
                setActiveJobId(null);
                setRoute('history');
              }}
            />
          )}
          {route === 'history' && (
            <HistoryPage
              onOpenJob={handleOpenJob}
              onJobDeleted={(deletedId) => {
                if (activeJobId === deletedId) {
                  setActiveJobId(null);
                }
              }}
            />
          )}
          {route === 'benchmark' && <BenchmarkPage />}
        </AppErrorBoundary>
      </main>

      <footer className="footer-note">
        EchoTrace Platform v2.0.0 — Deterministic Tree-sitter AST, Winnowed Fingerprinting, and Relationship Graph Analysis.
      </footer>
    </div>
  );
}

export default App;

const { createApp } = require('./app');

function startServer() {
  let runtime;
  try {
    runtime = createApp();
  } catch (err) {
    console.error(`Failed to start EchoTrace backend: ${err.message}`);
    process.exit(1);
    return null;
  }
  const { app, config, engine, close } = runtime;
  if (config.managedPublicRuntime && !config.apiKey && !config.allowUnauthenticatedBind) {
    console.warn(
      'Notice: Running EchoTrace on a managed cloud runtime without ECHOTRACE_API_KEY; ' +
      'public workbench endpoints are open (set ECHOTRACE_API_KEY in service environment to lock access).'
    );
  }
  const server = app.listen(config.port, config.host, async () => {
    const info = await engine.verifyBinary();
    console.log(
      `EchoTrace backend listening on http://${config.host}:${config.port} ` +
      `(engine=${info.available ? `${info.version} @ ${info.binary}` : `UNAVAILABLE: ${info.error}`})`
    );
  });

  let shuttingDown = false;
  const shutdown = async (signal) => {
    if (shuttingDown) return;
    shuttingDown = true;
    console.log(`Received ${signal}; shutting down EchoTrace backend...`);
    server.close(async () => {
      await close();
      process.exit(0);
    });
    setTimeout(async () => {
      await close();
      process.exit(1);
    }, 5000).unref();
  };

  process.on('SIGINT', () => shutdown('SIGINT'));
  process.on('SIGTERM', () => shutdown('SIGTERM'));
  return { server, close };
}

if (require.main === module) {
  startServer();
}

module.exports = { startServer };

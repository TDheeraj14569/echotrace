const { createApp } = require('./app');

function startServer() {
  const { app, config, engine, close } = createApp();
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

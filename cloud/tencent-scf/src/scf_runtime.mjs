import COS from 'cos-nodejs-sdk-v5';

import { createBarkNotifier } from './bark_notifier.mjs';
import { createCosStateStore } from './cos_state_store.mjs';
import { createHeartbeatHandler } from './heartbeat_handler.mjs';
import { createOfflineChecker } from './offline_checker.mjs';
import { readHeartbeatConfig, readOfflineConfig, readStateApiConfig } from './runtime_config.mjs';
import {
  createStateReadHandler,
  LEGACY_TEMPERATURE_SUMMARY,
  SHANGHAI_TEMPERATURE_SUMMARY_PATH,
  TEMPERATURE_SUMMARY_PATH,
} from './state_read_handler.mjs';

function credentialsFromEnvironment(env) {
  const SecretId = env?.TENCENTCLOUD_SECRETID;
  const SecretKey = env?.TENCENTCLOUD_SECRETKEY;
  const SecurityToken = env?.TENCENTCLOUD_SESSIONTOKEN;
  if (!SecretId || !SecretKey || !SecurityToken) {
    throw new Error('SCF invocation credentials are unavailable');
  }
  return { SecretId, SecretKey, SecurityToken };
}

function isHttpEvent(event) {
  return Boolean(event?.requestContext?.http?.method ?? event?.httpMethod);
}

function httpMethod(event) {
  return event?.requestContext?.http?.method ?? event?.httpMethod ?? '';
}

function httpPath(event) {
  const path = event?.rawPath ?? event?.requestContext?.http?.path ?? event?.path ?? '';
  return String(path).split('?')[0];
}

function createStore(config, env, CosCtor) {
  return createCosStateStore({
    cos: new CosCtor(credentialsFromEnvironment(env)),
    bucket: config.bucket,
    region: config.region,
  });
}

function rejectedRoute(statusCode, error) {
  return {
    statusCode,
    headers: {
      'content-type': 'application/json; charset=utf-8',
      'cache-control': 'no-store',
    },
    body: JSON.stringify({ ok: false, error }),
  };
}

function shanghaiConfigured(env) {
  return [env.SHANGHAI_DEVICE_SECRET, env.SHANGHAI_STATE_READ_TOKEN, env.SHANGHAI_BARK_KEY]
    .some((value) => value !== undefined);
}

export async function dispatchScfEvent(
  event,
  context,
  env = process.env,
  {
    CosCtor = COS,
    fetchImpl = fetch,
    minimumHeartbeatDurationMs = 500,
  } = {},
) {
  if (isHttpEvent(event)) {
    const path = httpPath(event);
    if (path === '' || path === '/') {
      if (httpMethod(event) !== 'POST') {
        return rejectedRoute(405, 'method_not_allowed');
      }
      const config = readHeartbeatConfig(env);
      try {
        Object.assign(config.deviceSecrets, readHeartbeatConfig(env, 'esp-sh1').deviceSecrets);
      } catch {
        // An unavailable Shanghai configuration leaves Beijing uploads enabled.
      }
      return createHeartbeatHandler({
        store: createStore(config, env, CosCtor),
        deviceSecrets: config.deviceSecrets,
        minimumDurationMs: minimumHeartbeatDurationMs,
      })(event);
    }
    const shanghai = path === SHANGHAI_TEMPERATURE_SUMMARY_PATH;
    const beijing = [TEMPERATURE_SUMMARY_PATH, LEGACY_TEMPERATURE_SUMMARY,
      '/api/v1/devices/esp1/state', '/api/v1/devices/tank01/state'].includes(path);
    if (!shanghai && !beijing) return rejectedRoute(400, 'invalid_device_id');
    const deviceId = shanghai ? 'esp-sh1' : 'esp1';
    let config;
    try {
      config = readStateApiConfig(env, deviceId);
    } catch (error) {
      if (!shanghai) throw error;
      return {
        statusCode: 503,
        headers: {
          'content-type': 'text/plain; charset=utf-8',
          'cache-control': 'no-store',
        },
        body: '温度数据暂不可用。',
      };
    }
    return createStateReadHandler({
      store: createStore(config, env, CosCtor),
      readToken: config.readToken,
      deviceId,
    })(event);
  }

  if (event?.Type === 'Timer') {
    const summary = { checked: 0, transitioned: 0, failed: 0 };
    const deviceIds = shanghaiConfigured(env) ? ['esp1', 'esp-sh1'] : ['esp1'];
    for (const deviceId of deviceIds) {
      try {
        const config = readOfflineConfig(env, deviceId);
        const result = await createOfflineChecker({
          store: createStore(config, env, CosCtor),
          notifier: createBarkNotifier({
            barkKey: config.barkKey,
            deviceName: deviceId === 'esp-sh1' ? '上海南美缸' : '温控ESP1号',
            fetchImpl,
          }),
          deviceIds: config.deviceIds,
          offlineAfterMs: config.offlineAfterMs,
        })();
        summary.checked += result.checked;
        summary.transitioned += result.transitioned;
        summary.failed += result.failed;
      } catch {
        summary.failed += 1;
      }
    }
    return summary;
  }

  return { ok: false, error: 'unsupported_event' };
}

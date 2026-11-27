import assert from 'node:assert/strict';
import test from 'node:test';

import {
  readHeartbeatConfig,
  readOfflineConfig,
  readStateApiConfig,
} from '../src/runtime_config.mjs';

const base = {
  COS_BUCKET: 'fishtank-monitor-1454792551',
  COS_REGION: 'ap-shanghai',
};

test('reads strict heartbeat configuration without defaults for secrets', () => {
  const config = readHeartbeatConfig({
    ...base,
    DEVICE_SECRETS_JSON: JSON.stringify({
      esp1: '0123456789abcdef0123456789abcdef',
    }),
  });

  assert.equal(config.bucket, base.COS_BUCKET);
  assert.equal(config.region, 'ap-shanghai');
  assert.deepEqual(Object.keys(config.deviceSecrets), ['esp1']);
});

test('reads an independent state API token', () => {
  const config = readStateApiConfig({
    ...base,
    STATE_READ_TOKEN: '0123456789abcdef0123456789abcdef',
  });
  assert.equal(config.readToken, '0123456789abcdef0123456789abcdef');
  assert.throws(
    () => readStateApiConfig({ ...base, STATE_READ_TOKEN: 'too-short' }),
    /STATE_READ_TOKEN/,
  );
});

test('reads offline configuration for the single safe-mode device', () => {
  const config = readOfflineConfig({
    ...base,
    DEVICE_IDS: 'esp1',
    BARK_KEY: 'private-bark-key',
    OFFLINE_AFTER_MS: '900000',
  });

  assert.deepEqual(config.deviceIds, ['esp1']);
  assert.equal(config.offlineAfterMs, 900_000);
  assert.equal(config.barkKey, 'private-bark-key');

  assert.throws(
    () => readOfflineConfig({ ...base, DEVICE_IDS: 'esp1', BARK_KEY: 'key1', OFFLINE_AFTER_MS: '1' }),
    /OFFLINE_AFTER_MS/,
  );
});

test('rejects missing, malformed, or unsafe configuration', () => {
  assert.throws(
    () => readHeartbeatConfig({ ...base, DEVICE_SECRETS_JSON: '{}' }),
    /DEVICE_SECRETS_JSON/,
  );
  assert.throws(
    () => readHeartbeatConfig({
      ...base,
      DEVICE_SECRETS_JSON: '{bad json',
    }),
    /DEVICE_SECRETS_JSON/,
  );
  assert.throws(
    () => readHeartbeatConfig({
      ...base,
      DEVICE_SECRETS_JSON: JSON.stringify({ '../tank': '0123456789abcdef' }),
    }),
    /esp1/,
  );
  assert.throws(
    () => readOfflineConfig({
      ...base,
      DEVICE_IDS: 'esp1,tank02',
      BARK_KEY: 'private-bark-key',
    }),
    /esp1/,
  );
  assert.throws(
    () => readHeartbeatConfig({
      ...base,
      DEVICE_SECRETS_JSON: JSON.stringify({
        esp1: '0123456789abcdef',
        tank02: '0123456789abcdef',
      }),
    }),
    /esp1/,
  );
  assert.throws(
    () => readHeartbeatConfig({
      ...base,
      COS_BUCKET: 'wrong-bucket-1454792551',
      DEVICE_SECRETS_JSON: JSON.stringify({ esp1: '0123456789abcdef' }),
    }),
    /COS_BUCKET/,
  );
});

const twoDevices = {
  ...base,
  DEVICE_SECRETS_JSON: JSON.stringify({ esp1: 'synthetic-beijing-secret' }),
  DEVICE_IDS: 'esp1',
  STATE_READ_TOKEN: 'synthetic-beijing-token-0000000000',
  BARK_KEY: 'synthetic-beijing-bark',
  SHANGHAI_DEVICE_SECRET: 'synthetic-shanghai-secret',
  SHANGHAI_STATE_READ_TOKEN: 'synthetic-shanghai-token-000000000',
  SHANGHAI_BARK_KEY: 'synthetic-shanghai-bark',
};

test('binds Shanghai configuration to its fixed identity, token and Bark recipient', () => {
  const heartbeat = readHeartbeatConfig(twoDevices, 'esp-sh1');
  assert.deepEqual(heartbeat.deviceSecrets, { 'esp-sh1': 'synthetic-shanghai-secret' });
  assert.equal(readStateApiConfig(twoDevices, 'esp-sh1').readToken, 'synthetic-shanghai-token-000000000');
  const offline = readOfflineConfig(twoDevices, 'esp-sh1');
  assert.deepEqual(offline.deviceIds, ['esp-sh1']);
  assert.equal(offline.barkKey, 'synthetic-shanghai-bark');
  assert.equal(offline.offlineAfterMs, 900_000);
  for (const reader of [readHeartbeatConfig, readStateApiConfig, readOfflineConfig]) {
    assert.throws(() => reader(twoDevices, 'arbitrary-device'), /device/i);
  }
});

test('rejects incomplete Shanghai fields and credentials shared across device boundaries locally', () => {
  for (const changes of [
    { SHANGHAI_DEVICE_SECRET: undefined },
    { SHANGHAI_DEVICE_SECRET: 'x'.repeat(257) },
    { SHANGHAI_STATE_READ_TOKEN: undefined },
    { SHANGHAI_BARK_KEY: undefined },
    { SHANGHAI_BARK_KEY: 'x'.repeat(257) },
    { SHANGHAI_DEVICE_SECRET: 'synthetic-beijing-secret' },
    { SHANGHAI_STATE_READ_TOKEN: twoDevices.STATE_READ_TOKEN },
    {
      SHANGHAI_DEVICE_SECRET: 'synthetic-shared-secret-and-token-00',
      SHANGHAI_STATE_READ_TOKEN: 'synthetic-shared-secret-and-token-00',
    },
  ]) {
    const configuration = { ...twoDevices, ...changes };
    assert.throws(() => readStateApiConfig(configuration, 'esp-sh1'), /SHANGHAI/);
    assert.equal(readStateApiConfig(configuration).readToken, twoDevices.STATE_READ_TOKEN);
    assert.deepEqual(readOfflineConfig(configuration).deviceIds, ['esp1']);
    assert.deepEqual(Object.keys(readHeartbeatConfig(configuration).deviceSecrets), ['esp1']);
  }
});

test('allows the approved temporary shared Bark phone while keeping Shanghai credentials separate', () => {
  const configuration = { ...twoDevices, SHANGHAI_BARK_KEY: twoDevices.BARK_KEY };
  assert.equal(readOfflineConfig(configuration, 'esp-sh1').barkKey, twoDevices.BARK_KEY);
  assert.equal(readStateApiConfig(configuration, 'esp-sh1').readToken, twoDevices.SHANGHAI_STATE_READ_TOKEN);
  assert.deepEqual(readHeartbeatConfig(configuration, 'esp-sh1').deviceSecrets,
    { 'esp-sh1': twoDevices.SHANGHAI_DEVICE_SECRET });
});

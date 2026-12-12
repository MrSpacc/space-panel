# Monitoring Web API

Both endpoints require the usual WebUI authentication. The sampler runs while the
built-in WebUI server runs, including when no browser is connected.

## GET /api/v2/monitoring/info

Example response

```json
{
  "time": 1782864005,
  "cpu": 17.4,
  "ram_total": 8589934592,
  "ram_used": 3221225472,
  "disk_percent": 25,
  "disks": [{"path": "/", "total": 4000000000, "used": 1000000000, "available": 2800000000}],
  "download": 5000000,
  "upload": 120000,
  "active": 3,
  "torrents": 10,
  "traffic": {
    "date": "2026-07-01",
    "day": {"host": {"rx": 26000000, "tx": 800000}, "client": {"rx": 25200000, "tx": 720000}},
    "month": {"host": {"rx": 26000000, "tx": 800000}, "client": {"rx": 25200000, "tx": 720000}}
  }
}
```

- The default sampling interval is 5 seconds. See [panel settings](sites.md). Time is Unix seconds. Missing or null metrics
  mean unavailable. CPU requires two samples. Disks refresh every 30 seconds by default.
- CPU is host busy time in percent. Used RAM is total minus available memory.
  Capacity and traffic use bytes. Disk usage is the highest used percentage
  among reported mounts. Available space excludes reserved blocks.
- Download and upload are torrent payload bytes per second. Active torrents
  currently transfer payload in either direction.
- Day and month begin at midnight in server local time. RX means received and
  TX means sent. Host sums non-loopback interfaces, so VPN and bridge traffic
  can appear on multiple interfaces. Client includes protocol overhead.
  CPU, RAM and host traffic use Linux procfs. Counts cover observed intervals
  only. A sampling interval crossing midnight belongs to the new day.
- History and totals are saved to monitoring-v1.json in the profile data folder
  every five minutes and at normal shutdown.

## GET /api/v2/monitoring/history?range=1h

Use 1h (default), 24h or 31d. Other values return HTTP 400.
The first range uses the configured sampling interval. The longer ranges use 60 and 3600 seconds.

```json
{"step":5,"points":[{"time":1782864005,"samples":1,"cpu":17.4,"ram_total":8589934592,"ram_used":3221225472,"disk_percent":25,"download":5000000,"upload":120000,"active":3,"torrents":10}]}
```

Points are ordered by bucket start. Longer ranges show averages. Leave gaps
when buckets are missing. The last bucket is provisional. For live charts,
replace points by timestamp instead of appending duplicates.

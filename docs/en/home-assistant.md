<!-- SPDX-License-Identifier: CC-BY-SA-4.0 -->
# Home Assistant

The box needs no integration of its own; `rest_command` and a REST sensor are enough. In `configuration.yaml`
(adjust the address of the box):

```yaml
rest_command:
  bootbox_start:
    url: "http://192.168.1.50/api/start"
    method: POST
    content_type: "application/json"
    payload: '{"pc": {{ pc | default(0) }}, "os": "{{ os }}", "immediate": true}'
  bootbox_queue:
    url: "http://192.168.1.50/api/queue/insert"
    method: POST
    content_type: "application/json"
    payload: '{"pc": {{ pc | default(0) }}, "os": "{{ os }}", "position": 1}'

rest:
  - resource: "http://192.168.1.50/api/status?pc=0"
    scan_interval: 15
    sensor:
      - name: "PC state"
        value_template: "{{ value_json.state.power }}"
      - name: "PC system"
        value_template: "{{ value_json.state.running or 'off' }}"
      - name: "PC next start"
        value_template: "{{ value_json.state.next }}"
```

A dashboard button that wakes the PC with Windows:

```yaml
type: button
name: PC with Windows
icon: mdi:microsoft-windows
tap_action:
  action: perform-action
  perform_action: rest_command.bootbox_start
  data:
    os: windows
```

Automations can use this to, for example, put Bazzite at position 1 in the evening (`rest_command.bootbox_queue` with
`os: bazzite`). The IDs of the systems are shown in the web interface under "Systems".

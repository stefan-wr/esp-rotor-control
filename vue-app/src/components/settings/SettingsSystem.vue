<template>
  <div class="flex-vst gap-one">
    <h2 class="medium hide-m flex-self-start">{{ $t('settings.system') }}</h2>
    <HardwareStatus></HardwareStatus>
    <Disconnect></Disconnect>
    <PinConfig></PinConfig>
    <Reboot></Reboot>
    <Hostname></Hostname>
    <MqttSettings></MqttSettings>
    <RotctldSettings></RotctldSettings>
    <FirmwareVersion></FirmwareVersion>
    <FirmwareSource></FirmwareSource>
    <FirmwareUpdate></FirmwareUpdate>
  </div>
</template>

<script setup>
import HardwareStatus from '@/components/settings/HardwareStatus.vue';
import Disconnect from '@/components/settings/Disconnect.vue';
import PinConfig from '@/components/settings/PinConfig.vue';
import Reboot from '@/components/settings/Reboot.vue';
import Hostname from '@/components/settings/Hostname.vue';
import MqttSettings from '@/components/settings/MqttSettings.vue';
import RotctldSettings from '@/components/settings/RotctldSettings.vue';
import FirmwareSource from '@/components/settings/FirmwareSource.vue';
import FirmwareVersion from '@/components/settings/FirmwareVersion.vue';
import FirmwareUpdate from '@/components/settings/FirmwareUpdate.vue';
</script>


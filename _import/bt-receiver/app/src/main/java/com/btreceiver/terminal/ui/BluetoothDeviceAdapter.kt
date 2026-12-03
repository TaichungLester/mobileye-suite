package com.btreceiver.terminal.ui

import android.bluetooth.BluetoothDevice
import android.view.LayoutInflater
import android.view.View
import android.view.ViewGroup
import androidx.recyclerview.widget.DiffUtil
import androidx.recyclerview.widget.RecyclerView
import com.btreceiver.terminal.R
import com.btreceiver.terminal.databinding.ItemBluetoothDeviceBinding
import com.btreceiver.terminal.model.BluetoothDeviceItem

/**
 * Shared adapter for both the paired-devices and nearby-devices lists.
 * Paired items show a 連線/取消連線 button reflecting [setActiveConnection] plus
 * a 取消配對 button; unpaired items show a single 配對 button. Diffing is by MAC
 * address, which is what actually identifies a device across repeated scan
 * callbacks - this is what keeps a device from appearing twice in the list
 * even if ACTION_FOUND fires for it more than once in a single discovery
 * session.
 */
class BluetoothDeviceAdapter(
    private val onConnectClick: (BluetoothDeviceItem) -> Unit,
    private val onDisconnectClick: () -> Unit,
    private val onPairClick: (BluetoothDeviceItem) -> Unit,
    private val onUnpairClick: (BluetoothDeviceItem) -> Unit,
) : RecyclerView.Adapter<BluetoothDeviceAdapter.ViewHolder>() {

    private val items = mutableListOf<BluetoothDeviceItem>()
    private var activeAddress: String? = null
    private var activeIsConnected = false

    fun submitList(newItems: List<BluetoothDeviceItem>) {
        val diff = DiffUtil.calculateDiff(
            object : DiffUtil.Callback() {
                override fun getOldListSize() = items.size
                override fun getNewListSize() = newItems.size
                override fun areItemsTheSame(oldPos: Int, newPos: Int) =
                    items[oldPos].address == newItems[newPos].address

                override fun areContentsTheSame(oldPos: Int, newPos: Int) =
                    items[oldPos] == newItems[newPos]
            }
        )
        items.clear()
        items.addAll(newItems)
        diff.dispatchUpdatesTo(this)
    }

    /** [address] is the device currently connecting/connected, or null if none. */
    fun setActiveConnection(address: String?, isConnected: Boolean) {
        if (activeAddress == address && activeIsConnected == isConnected) return
        activeAddress = address
        activeIsConnected = isConnected
        notifyDataSetChanged()
    }

    override fun onCreateViewHolder(parent: ViewGroup, viewType: Int): ViewHolder {
        val binding = ItemBluetoothDeviceBinding.inflate(
            LayoutInflater.from(parent.context),
            parent,
            false
        )
        return ViewHolder(binding)
    }

    override fun onBindViewHolder(holder: ViewHolder, position: Int) {
        holder.bind(items[position])
    }

    override fun getItemCount(): Int = items.size

    inner class ViewHolder(private val binding: ItemBluetoothDeviceBinding) :
        RecyclerView.ViewHolder(binding.root) {

        fun bind(item: BluetoothDeviceItem) {
            val context = binding.root.context
            binding.deviceNameText.text = item.name
            binding.deviceAddressText.text = item.address
            binding.deviceRssiText.text = if (item.rssi != null) {
                context.getString(R.string.format_rssi, item.rssi)
            } else {
                context.getString(R.string.rssi_unavailable)
            }

            when (item.bondState) {
                BluetoothDevice.BOND_BONDED -> {
                    binding.deviceStatusText.text = context.getString(R.string.status_paired)

                    binding.actionButton.visibility = View.VISIBLE
                    binding.actionButton.isEnabled = true
                    binding.actionButton.text = context.getString(R.string.action_unpair)
                    binding.actionButton.setOnClickListener { onUnpairClick(item) }

                    binding.connectButton.visibility = View.VISIBLE
                    if (item.address == activeAddress) {
                        if (activeIsConnected) {
                            binding.connectButton.isEnabled = true
                            binding.connectButton.text = context.getString(R.string.action_cancel_connection)
                            binding.connectButton.setOnClickListener { onDisconnectClick() }
                        } else {
                            binding.connectButton.isEnabled = false
                            binding.connectButton.text = context.getString(R.string.status_connecting_short)
                            binding.connectButton.setOnClickListener(null)
                        }
                    } else {
                        binding.connectButton.isEnabled = true
                        binding.connectButton.text = context.getString(R.string.action_connect)
                        binding.connectButton.setOnClickListener { onConnectClick(item) }
                    }
                }

                BluetoothDevice.BOND_BONDING -> {
                    binding.deviceStatusText.text = context.getString(R.string.status_bonding)
                    binding.connectButton.visibility = View.GONE
                    binding.actionButton.visibility = View.VISIBLE
                    binding.actionButton.isEnabled = false
                    binding.actionButton.text = context.getString(R.string.status_bonding)
                }

                else -> {
                    binding.deviceStatusText.text = context.getString(R.string.status_not_paired)
                    binding.connectButton.visibility = View.GONE
                    binding.actionButton.visibility = View.VISIBLE
                    binding.actionButton.isEnabled = true
                    binding.actionButton.text = context.getString(R.string.action_pair)
                    binding.actionButton.setOnClickListener { onPairClick(item) }
                }
            }
        }
    }
}
